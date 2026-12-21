#include <errno.h>
#include <inttypes.h>
#include <stddef.h>

#include <bluetooth/gatt_dm.h>
#include <bluetooth/scan.h>
#include <bluetooth/services/hogp.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/drivers/retained_mem.h>
#include <zephyr/drivers/usb/udc.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/hash_function.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/types.h>
#include <zephyr/usb/class/usbd_hid.h>
#include <zephyr/usb/usbd.h>

#include "config.h"
#include "config_pb.h"
#include "descriptor_parser.h"
#include "git_describe.h"
#include "globals.h"
#include "message_log.h"
#include "malloc_guard.h"
#include "our_descriptor.h"
#include "platform.h"
#include "remapper.h"

LOG_MODULE_REGISTER(remapper, LOG_LEVEL_DBG);

#define CHK(X) ({ int err = X; if (err != 0) { LOG_ERR("%s returned %d (%s:%d)", #X, err, __FILE__, __LINE__); } err == 0; })

static const int SCAN_DELAY_MS = 1000;
static const int CLEAR_BONDS_BUTTON_PRESS_MS = 3000;

// these macros don't work in C++ when used directly ("taking address of temporary array")
static auto const BT_UUID_HIDS_ = (struct bt_uuid_16) BT_UUID_INIT_16(BT_UUID_HIDS_VAL);
static auto const BT_UUID_HIDS_REPORT_ = (struct bt_uuid_16) BT_UUID_INIT_16(BT_UUID_HIDS_REPORT_VAL);
static auto const BT_UUID_HIDS_REPORT_REF_ = (struct bt_uuid_16) BT_UUID_INIT_16(BT_UUID_HIDS_REPORT_REF_VAL);
static auto const BT_UUID_DIS_ = (struct bt_uuid_16) BT_UUID_INIT_16(BT_UUID_DIS_VAL);
static auto const BT_UUID_DIS_PNP_ID_ = (struct bt_uuid_16) BT_UUID_INIT_16(BT_UUID_DIS_PNP_ID_VAL);
static auto BT_ADDR_LE_ANY_ = BT_ADDR_LE_ANY[0];
static auto BT_CONN_LE_CREATE_CONN_ = BT_CONN_LE_CREATE_CONN[0];

static struct bt_hogp hogps[CONFIG_BT_MAX_CONN];
static bool discovery_started[CONFIG_BT_MAX_CONN];
// From the Device Information Service's PnP ID, for quirks.
static uint16_t device_vid[CONFIG_BT_MAX_CONN];
static uint16_t device_pid[CONFIG_BT_MAX_CONN];

static K_SEM_DEFINE(usb_sem0, 1, 1);
static K_SEM_DEFINE(usb_sem1, 1, 1);

static struct k_mutex mutexes[(uint8_t) MutexId::N];

static struct k_mutex get_report_mutex;
static uint8_t get_report_buf[64];
static bool get_report_response_ready = false;

static const struct device* hid_dev0 = DEVICE_DT_GET(DT_NODELABEL(hid_dev_0));
static const struct device* hid_dev1 = DEVICE_DT_GET(DT_NODELABEL(hid_dev_1));  // config interface

// usbd_hid names its classes after devicetree instance numbers.
BUILD_ASSERT(DT_SAME_NODE(DT_INST(0, zephyr_hid_device), DT_NODELABEL(hid_dev_0)));
BUILD_ASSERT(DT_SAME_NODE(DT_INST(1, zephyr_hid_device), DT_NODELABEL(hid_dev_1)));

struct report_type {
    uint16_t interface;
    uint8_t report_id;
    uint8_t len;
    uint8_t data[65];
};

struct descriptor_type {
    uint16_t size;
    uint8_t conn_idx;
    uint16_t vid;
    uint16_t pid;
    uint8_t data[512];
};

struct hogp_ready_type {
    struct bt_hogp* hogp;
};

struct disconnected_type {
    uint8_t conn_idx;
};

struct pairing_result_type {
    bt_addr_le_t addr;
    bool failed;
    uint8_t reason;
};

struct set_report_type {
    uint8_t report_id;
    uint8_t interface;
    uint16_t len;
    uint8_t data[64];
};

K_MSGQ_DEFINE(report_q, sizeof(struct report_type), 16, 4);
K_MSGQ_DEFINE(descriptor_q, sizeof(struct descriptor_type), 2, 4);
K_MSGQ_DEFINE(hogp_ready_q, sizeof(struct hogp_ready_type), CONFIG_BT_MAX_CONN, 4);
K_MSGQ_DEFINE(disconnected_q, sizeof(struct disconnected_type), CONFIG_BT_MAX_CONN, 4);
K_MSGQ_DEFINE(pairing_result_q, sizeof(struct pairing_result_type), 4, 4);
K_MSGQ_DEFINE(set_report_q, sizeof(struct set_report_type), 8, 4);
ATOMIC_DEFINE(tick_pending, 1);

#define SW0_NODE DT_ALIAS(sw0)
#if !DT_NODE_HAS_STATUS(SW0_NODE, okay)
#error "Unsupported board: sw0 devicetree alias is not defined"
#endif

#define LED0_NODE DT_ALIAS(led0)
#if !DT_NODE_HAS_STATUS(LED0_NODE, okay)
#error "Unsupported board: led0 devicetree alias is not defined"
#endif

#define LED1_NODE DT_ALIAS(led1)
#if !DT_NODE_HAS_STATUS(LED1_NODE, okay)
#error "Unsupported board: led1 devicetree alias is not defined"
#endif

static const struct gpio_dt_spec button = GPIO_DT_SPEC_GET(SW0_NODE, gpios);

static struct gpio_callback button_cb_data;

static const struct gpio_dt_spec led0 = GPIO_DT_SPEC_GET(LED0_NODE, gpios);
static const struct gpio_dt_spec led1 = GPIO_DT_SPEC_GET(LED1_NODE, gpios);

static bool scanning = false;
static bool peers_only = true;

static struct bt_le_conn_param* conn_param = BT_LE_CONN_PARAM(6, 6, 44, 400);

static void activity_led_off_work_fn(struct k_work* work) {
    gpio_pin_set_dt(&led0, false);
}
static K_WORK_DELAYABLE_DEFINE(activity_led_off_work, activity_led_off_work_fn);

enum class LedMode {
    OFF = 0,
    ON = 1,
    BLINK = 2,
};

static atomic_t led_blink_count = ATOMIC_INIT(0);
static atomic_t led_mode = (atomic_t) ATOMIC_INIT(LedMode::OFF);
static int led_blinks_left = 0;
static bool next_blink_state = true;

static void led_work_fn(struct k_work* work);
static K_WORK_DELAYABLE_DEFINE(led_work, led_work_fn);

static void led_work_fn(struct k_work* work) {
    LedMode my_led_mode = (LedMode) atomic_get(&led_mode);
    switch (my_led_mode) {
        case LedMode::OFF:
            gpio_pin_set_dt(&led1, false);
            break;
        case LedMode::ON:
            gpio_pin_set_dt(&led1, true);
            break;
        case LedMode::BLINK: {
            int next_work = 0;
            if (next_blink_state) {
                if (led_blinks_left > 0) {
                    led_blinks_left--;
                    gpio_pin_set_dt(&led1, true);
                    next_blink_state = false;
                    next_work = 100;
                } else {
                    led_blinks_left = atomic_get(&led_blink_count);
                    gpio_pin_set_dt(&led1, false);
                    next_work = 1000;
                }
            } else {
                gpio_pin_set_dt(&led1, false);
                next_blink_state = true;
                next_work = 100;
            }
            k_work_reschedule(&led_work, K_MSEC(next_work));
            break;
        }
    }
}

static void set_led_mode(LedMode led_mode_) {
    if (atomic_set(&led_mode, (atomic_val_t) led_mode_) != (atomic_val_t) led_mode_) {
        k_work_reschedule(&led_work, K_NO_WAIT);
    }
}

static void scan_start() {
    // Some devices (e.g. the Stadia controller) only have the HID service UUID
    // in the scan response, so we need active scanning to see it. Bonded peers
    // are matched by address, so passive scanning is enough for them.
    if (CHK(bt_scan_start(peers_only ? BT_SCAN_TYPE_SCAN_PASSIVE : BT_SCAN_TYPE_SCAN_ACTIVE))) {
        LOG_DBG("Scanning started.");
        scanning = true;
    }
}

static void scan_stop() {
    if (CHK(bt_scan_stop())) {
        LOG_DBG("Scanning stopped.");
        scanning = false;
        set_led_mode(LedMode::BLINK);
    }
}

static void process_bond(const struct bt_bond_info* info, void* user_data) {
    char addr_str[BT_ADDR_LE_STR_LEN];
    bt_addr_le_to_str(&info->addr, addr_str, sizeof(addr_str));
    LOG_DBG("%s", addr_str);
    (*((int*) user_data))++;
    CHK(bt_scan_filter_add(BT_SCAN_FILTER_TYPE_ADDR, &info->addr));
}

static void count_conn_cb(struct bt_conn* conn, void* data) {
    (*((int*) data))++;
}

static int count_connections() {
    int conn_count = 0;
    bt_conn_foreach(BT_CONN_TYPE_LE, count_conn_cb, &conn_count);
    atomic_set(&led_blink_count, conn_count);
    return conn_count;
}

static bool scan_setup_filters() {
    bt_scan_filter_remove_all();

    if (!CHK(bt_scan_filter_add(BT_SCAN_FILTER_TYPE_UUID, (struct bt_uuid*) &BT_UUID_HIDS_))) {
        return false;
    }

    int bonded_count = 0;
    bt_foreach_bond(BT_ID_DEFAULT, process_bond, &bonded_count);

    int conn_count = count_connections();

    uint8_t filter_mode;

    // When reconnecting, some devices (e.g. the Stadia controller) advertise
    // with no data at all for a while, so we don't require the HID service
    // UUID from bonded peers, the address is enough.
    if (peers_only && (bonded_count > 0)) {
        if (conn_count == bonded_count) {
            LOG_DBG("all bonded peers connected, not scanning");
            return false;
        }
        filter_mode = BT_SCAN_ADDR_FILTER;
        LOG_DBG("scanning for bonded peers only");
    } else {
        filter_mode = BT_SCAN_UUID_FILTER;
        LOG_DBG("scanning for new peers");
        peers_only = false;
    }

    if (!CHK(bt_scan_filter_enable(filter_mode, false))) {
        return false;
    }

    return true;
}

static void scan_start_work_fn(struct k_work* work) {
    if (scanning) {
        scan_stop();
    }
    if (scan_setup_filters()) {
        scan_start();
        set_led_mode(peers_only ? LedMode::BLINK : LedMode::ON);
    } else {
        set_led_mode(LedMode::BLINK);
    }

    static bool pairing_mode = false;
    if (pairing_mode != !peers_only) {
        pairing_mode = !peers_only;
        log_message(LogType::GENERAL, pairing_mode ? "Entered pairing mode" : "Exited pairing mode");
    }
}
static K_WORK_DELAYABLE_DEFINE(scan_start_work, scan_start_work_fn);

static void scan_stop_work_fn(struct k_work* work) {
    scan_stop();
    k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));
}
static K_WORK_DEFINE(scan_stop_work, scan_stop_work_fn);

static void disconnect_conn(struct bt_conn* conn, void* data) {
    CHK(bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN));
}

static void clear_bonds_work_fn(struct k_work* work) {
    if (CHK(bt_unpair(BT_ID_DEFAULT, &BT_ADDR_LE_ANY_))) {
        LOG_INF("Bonds cleared.");
    } else {
        return;
    }

    scan_stop();
    bt_conn_foreach(BT_CONN_TYPE_LE, disconnect_conn, NULL);
    k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));
}
static K_WORK_DEFINE(clear_bonds_work, clear_bonds_work_fn);

static void scan_filter_match(struct bt_scan_device_info* device_info, struct bt_scan_filter_match* filter_match, bool connectable) {
    char addr[BT_ADDR_LE_STR_LEN];

    bt_addr_le_to_str(device_info->recv_info->addr, addr, sizeof(addr));

    LOG_INF("%s address: %s connectable: %s", __func__, addr, connectable ? "yes" : "no");
}

static void scan_connecting_error(struct bt_scan_device_info* device_info) {
    LOG_WRN("");
}

static void scan_connecting(struct bt_scan_device_info* device_info, struct bt_conn* conn) {
    LOG_INF("");
}

// XXX this hasn't been tested in practice
static void scan_filter_no_match(struct bt_scan_device_info* device_info, bool connectable) {
    struct bt_conn* conn;
    char addr[BT_ADDR_LE_STR_LEN];

    if (device_info->recv_info->adv_type == BT_GAP_ADV_TYPE_ADV_DIRECT_IND) {
        bt_addr_le_to_str(device_info->recv_info->addr, addr, sizeof(addr));
        LOG_INF("Direct advertising received from %s", addr);
        scan_stop();  // XXX

        if (CHK(bt_conn_le_create(device_info->recv_info->addr, &BT_CONN_LE_CREATE_CONN_, device_info->conn_param, &conn))) {
            bt_conn_unref(conn);
        }
    }
}

BT_SCAN_CB_INIT(scan_cb, scan_filter_match, scan_filter_no_match, scan_connecting_error, scan_connecting);

// This is a workaround for Xbox controllers (the Adaptive Controller and the
// Wireless Controller at least) that send UUIDs like this:
// 00002a4a-0000-0000-0000-000000000000 in Find Information responses.
// This is not the correct UUID128 representation for UUID16(2a4a), which would be:
// 00002a4a-0000-1000-8000-00805f9b34fb
static void patch_broken_uuids(struct bt_gatt_dm* dm) {
    const struct bt_gatt_dm_attr* attr = NULL;
    char str1[BT_UUID_STR_LEN];
    char str2[BT_UUID_STR_LEN];

    while (NULL != (attr = bt_gatt_dm_attr_next(dm, attr))) {
        if (attr->uuid->type == BT_UUID_TYPE_128) {
            bool needs_fix = true;
            for (int i = 0; i < 16; i++) {
                if ((i != 12) && (i != 13) && (BT_UUID_128(attr->uuid)->val[i] != 0)) {
                    needs_fix = false;
                    break;
                }
            }
            if (needs_fix) {
                bt_uuid_to_str(attr->uuid, str1, sizeof(str1));
                *((bt_uuid_16*) attr->uuid) = {
                    .uuid = { BT_UUID_TYPE_16 },
                    .val = (uint16_t) (BT_UUID_128(attr->uuid)->val[13] << 8 | BT_UUID_128(attr->uuid)->val[12])
                };
                bt_uuid_to_str(attr->uuid, str2, sizeof(str2));
                LOG_INF("%s -> %s", str1, str2);
            }
        }
    }
}

// The HOGP library guesses the type of each report from its characteristic
// properties (write without response -> output, notify -> input, otherwise
// feature) and then fails if the Report Reference descriptor disagrees.
// Some devices have reports whose properties don't match their type: the
// Stadia controller has output reports that don't support write without
// response, and ZMK keyboards with smooth scrolling enabled have a feature
// report that does. So before handing the discovery data over to the library,
// we read the Report Reference of every report and adjust the properties so
// that the library's guess matches the declared type.
//
// There's only one discovery in progress at a time, so this state is global.
static struct bt_gatt_dm* patch_dm;
static struct bt_hogp* patch_hogp;
static const struct bt_gatt_dm_attr* patch_chrc;
static struct bt_gatt_read_params report_ref_read_params;

static void patch_report_types_next();

static uint8_t on_report_ref_read(struct bt_conn* conn, uint8_t err, struct bt_gatt_read_params* params, const void* data, uint16_t length) {
    if (err) {
        LOG_ERR("err=%d", err);
    } else if (data && (length == 2)) {
        struct bt_gatt_chrc* chrc = bt_gatt_dm_attr_chrc_val(patch_chrc);
        uint8_t original_properties = chrc->properties;

        switch (((const uint8_t*) data)[1]) {
            case BT_HIDS_REPORT_TYPE_INPUT:
                chrc->properties |= BT_GATT_CHRC_NOTIFY;
                chrc->properties &= ~BT_GATT_CHRC_WRITE_WITHOUT_RESP;
                break;
            case BT_HIDS_REPORT_TYPE_OUTPUT:
                chrc->properties |= BT_GATT_CHRC_WRITE_WITHOUT_RESP;
                chrc->properties &= ~BT_GATT_CHRC_NOTIFY;
                break;
            case BT_HIDS_REPORT_TYPE_FEATURE:
                chrc->properties &= ~(BT_GATT_CHRC_WRITE_WITHOUT_RESP | BT_GATT_CHRC_NOTIFY);
                break;
            default:
                break;
        }

        if (chrc->properties != original_properties) {
            LOG_INF("report ID %u type %u: properties 0x%02x -> 0x%02x",
                ((const uint8_t*) data)[0], ((const uint8_t*) data)[1], original_properties, chrc->properties);
        }
    }

    patch_report_types_next();

    return BT_GATT_ITER_STOP;
}

static void patch_report_types_next() {
    struct bt_conn* conn = bt_gatt_dm_conn_get(patch_dm);

    while (NULL != (patch_chrc = bt_gatt_dm_char_next(patch_dm, patch_chrc))) {
        const struct bt_gatt_chrc* chrc = bt_gatt_dm_attr_chrc_val(patch_chrc);
        if (bt_uuid_cmp(chrc->uuid, (struct bt_uuid*) &BT_UUID_HIDS_REPORT_)) {
            continue;
        }

        const struct bt_gatt_dm_attr* gatt_desc = bt_gatt_dm_desc_by_uuid(patch_dm, patch_chrc, (struct bt_uuid*) &BT_UUID_HIDS_REPORT_REF_);
        if (!gatt_desc) {
            continue;
        }

        report_ref_read_params.func = on_report_ref_read;
        report_ref_read_params.handle_count = 1;
        report_ref_read_params.single.handle = gatt_desc->handle;
        report_ref_read_params.single.offset = 0;

        if (CHK(bt_gatt_read(conn, &report_ref_read_params))) {
            return;
        }
    }

    // If the device disconnected while we were reading, don't assign the
    // handles to a dead connection.
    struct bt_conn_info info;
    if (CHK(bt_conn_get_info(conn, &info)) && (info.state == BT_CONN_STATE_CONNECTED)) {
        CHK(bt_hogp_handles_assign(patch_dm, patch_hogp));  // XXX disconnect if this fails?
    }
    CHK(bt_gatt_dm_data_release(patch_dm));
    patch_dm = NULL;
    k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));
}

static void discovery_completed_cb(struct bt_gatt_dm* dm, void* context) {
    LOG_INF("");
    patch_broken_uuids(dm);
    patch_dm = dm;
    patch_hogp = (struct bt_hogp*) context;
    patch_chrc = NULL;
    patch_report_types_next();
}

static void discovery_service_not_found_cb(struct bt_conn* conn, void* context) {
    LOG_WRN("");
    k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));
}

static void discovery_error_found_cb(struct bt_conn* conn, int err, void* context) {
    LOG_ERR("err=%d", err);
    k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));
}

static const struct bt_gatt_dm_cb discovery_cb = {
    .completed = discovery_completed_cb,
    .service_not_found = discovery_service_not_found_cb,
    .error_found = discovery_error_found_cb,
};

static void gatt_discover_hids(struct bt_conn* conn) {
    uint8_t conn_idx = bt_conn_index(conn);
    if (!CHK(bt_gatt_dm_start(conn, (struct bt_uuid*) &BT_UUID_HIDS_, &discovery_cb, &hogps[conn_idx]))) {
        discovery_started[conn_idx] = false;
        k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));
    }
}

// Before the HID service, we read the vendor and product ID from the Device
// Information Service. It's mandatory for HID devices, but if it's missing or
// anything goes wrong, we carry on without the IDs (no quirks will apply).
//
// We keep the discovery data until the read completes and then start the HID
// service discovery from the read callback, so no other connection can take
// the discovery manager in between.
static struct bt_gatt_dm* dis_dm;
static struct bt_gatt_read_params pnp_id_read_params;

static uint8_t on_pnp_id_read(struct bt_conn* conn, uint8_t err, struct bt_gatt_read_params* params, const void* data, uint16_t length) {
    uint8_t conn_idx = bt_conn_index(conn);

    if (err) {
        LOG_ERR("err=%d", err);
    } else if (data && (length >= 7)) {
        const uint8_t* pnp_id = (const uint8_t*) data;
        // pnp_id[0] is the vendor ID source (1 = Bluetooth SIG, 2 = USB-IF).
        device_vid[conn_idx] = sys_get_le16(&pnp_id[1]);
        device_pid[conn_idx] = sys_get_le16(&pnp_id[3]);
        LOG_INF("vid=0x%04x, pid=0x%04x (source %u)", device_vid[conn_idx], device_pid[conn_idx], pnp_id[0]);
    } else {
        LOG_WRN("unexpected PnP ID length: %u", length);
    }

    CHK(bt_gatt_dm_data_release(dis_dm));
    dis_dm = NULL;
    gatt_discover_hids(conn);

    return BT_GATT_ITER_STOP;
}

static void dis_discovery_completed_cb(struct bt_gatt_dm* dm, void* context) {
    patch_broken_uuids(dm);
    const struct bt_gatt_dm_attr* gatt_chrc = bt_gatt_dm_char_by_uuid(dm, (struct bt_uuid*) &BT_UUID_DIS_PNP_ID_);
    const struct bt_gatt_dm_attr* gatt_desc = gatt_chrc ? bt_gatt_dm_desc_by_uuid(dm, gatt_chrc, (struct bt_uuid*) &BT_UUID_DIS_PNP_ID_) : NULL;
    struct bt_conn* conn = bt_gatt_dm_conn_get(dm);

    if (gatt_desc) {
        dis_dm = dm;
        pnp_id_read_params.func = on_pnp_id_read;
        pnp_id_read_params.handle_count = 1;
        pnp_id_read_params.single.handle = gatt_desc->handle;
        pnp_id_read_params.single.offset = 0;
        if (CHK(bt_gatt_read(conn, &pnp_id_read_params))) {
            return;
        }
        dis_dm = NULL;
    } else {
        LOG_WRN("PnP ID not found");
    }

    CHK(bt_gatt_dm_data_release(dm));
    gatt_discover_hids(conn);
}

static void dis_discovery_service_not_found_cb(struct bt_conn* conn, void* context) {
    LOG_WRN("");
    gatt_discover_hids(conn);
}

static void dis_discovery_error_found_cb(struct bt_conn* conn, int err, void* context) {
    LOG_ERR("err=%d", err);
    gatt_discover_hids(conn);
}

static const struct bt_gatt_dm_cb dis_discovery_cb = {
    .completed = dis_discovery_completed_cb,
    .service_not_found = dis_discovery_service_not_found_cb,
    .error_found = dis_discovery_error_found_cb,
};

static void gatt_discover(struct bt_conn* conn) {
    uint8_t conn_idx = bt_conn_index(conn);
    device_vid[conn_idx] = 0;
    device_pid[conn_idx] = 0;
    if (!CHK(bt_gatt_dm_start(conn, (struct bt_uuid*) &BT_UUID_DIS_, &dis_discovery_cb, NULL))) {
        discovery_started[conn_idx] = false;
        k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));
    }
}

static int64_t button_pressed_at;

static void button_cb(const struct device* dev, struct gpio_callback* cb, uint32_t pins) {
    int button_state = gpio_pin_get(dev, button.pin);
    if (button_state) {
        button_pressed_at = k_uptime_get();
    } else {
        if (k_uptime_get() - button_pressed_at > CLEAR_BONDS_BUTTON_PRESS_MS) {
            clear_bonds();
        } else {
            pair_new_device();
        }
    }
}

static void connected(struct bt_conn* conn, uint8_t conn_err) {
    char addr[BT_ADDR_LE_STR_LEN];

    scanning = false;
    count_connections();
    set_led_mode(LedMode::BLINK);

    bt_addr_le_to_str(bt_conn_get_dst(conn), addr, sizeof(addr));

    if (conn_err) {
        LOG_ERR("Failed to connect to %s (conn_err=%u).", addr, conn_err);
        k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));

        return;
    }

    LOG_INF("%s", addr);

    CHK(bt_conn_set_security(conn, BT_SECURITY_L2));
}

static void disconnected(struct bt_conn* conn, uint8_t reason) {
    char addr[BT_ADDR_LE_STR_LEN];

    bt_addr_le_to_str(bt_conn_get_dst(conn), addr, sizeof(addr));

    LOG_INF("%s (reason=%u)", addr, reason);

    uint8_t conn_idx = bt_conn_index(conn);

    discovery_started[conn_idx] = false;

    if (bt_hogp_assign_check(&hogps[conn_idx])) {
        bt_hogp_release(&hogps[conn_idx]);
    }

    struct disconnected_type disconnected_item = { .conn_idx = conn_idx };
    CHK(k_msgq_put(&disconnected_q, &disconnected_item, K_NO_WAIT));

    count_connections();

    k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));
}

static void security_changed(struct bt_conn* conn, bt_security_t level, enum bt_security_err err) {
    char addr[BT_ADDR_LE_STR_LEN];

    bt_addr_le_to_str(bt_conn_get_dst(conn), addr, sizeof(addr));

    if (!err) {
        LOG_INF("%s, level=%u.", addr, level);
        peers_only = true;
        // Some devices (e.g. the Stadia controller) refresh the encryption
        // right after reconnecting, so we get here twice. Discovering again
        // would reassign the HOGP handles, which frees the reports without
        // unsubscribing them, and then subscribing fails.
        uint8_t conn_idx = bt_conn_index(conn);
        if (!discovery_started[conn_idx]) {
            discovery_started[conn_idx] = true;
            gatt_discover(conn);
        }
    } else {
        LOG_ERR("security failed: %s, level=%u, err=%d", addr, level, err);
    }
}

static void le_param_updated(struct bt_conn* conn, uint16_t interval, uint16_t latency, uint16_t timeout) {
    LOG_INF("interval=%u, latency=%u, timeout=%u", interval, latency, timeout);
}

static bool le_param_req(struct bt_conn* conn, struct bt_le_conn_param* param) {
    LOG_INF("interval_min=%d, interval_max=%d, latency=%d, timeout=%d", param->interval_min, param->interval_max, param->latency, param->timeout);
    param->interval_max = param->interval_min;
    return true;
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
    .connected = connected,
    .disconnected = disconnected,
    .le_param_req = le_param_req,
    .le_param_updated = le_param_updated,
    .security_changed = security_changed,
};

static void scan_init() {
    struct bt_scan_init_param scan_init = {
        .scan_param = NULL,
        .connect_if_match = 1,
        .conn_param = conn_param,
    };

    bt_scan_init(&scan_init);
    bt_scan_cb_register(&scan_cb);
}

static int8_t hogp_index(struct bt_hogp* hogp) {
    for (int i = 0; i < CONFIG_BT_MAX_CONN; i++) {
        if (&hogps[i] == hogp) {
            return i;
        }
    }

    LOG_ERR("unknown hogp!");
    return -1;
}

static uint8_t hogp_notify_cb(struct bt_hogp* hogp, struct bt_hogp_rep_info* rep, uint8_t err, const uint8_t* data) {
    k_work_reschedule(&activity_led_off_work, K_MSEC(50));  // XXX what if work_fn is currently running? it might turn the led off after we turn it on
    gpio_pin_set_dt(&led0, true);

    if (!data) {
        return BT_GATT_ITER_STOP;
    }

    if (scanning) {
        scanning = false;  // more reports can come in before we actually stop scanning; there's probably a scenario where this causes trouble though
        k_work_submit(&scan_stop_work);
    } else {
        k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));
    }

    static struct report_type buf;
    buf.interface = hogp_index(hogp) << 8;
    buf.report_id = bt_hogp_rep_id(rep);
    buf.len = MIN(bt_hogp_rep_size(rep), sizeof(buf.data));

    memcpy(buf.data, data, buf.len);
    if (k_msgq_put(&report_q, &buf, K_NO_WAIT)) {
        //        printk("error in k_msg_put(report_q\n");
    }

    return BT_GATT_ITER_CONTINUE;
}

// XXX is this ready for simultaneous connection setup? is discovery ready? do we care?
static struct descriptor_type their_descriptor;

static void hogp_map_read_cb(struct bt_hogp* hogp, uint8_t err, const uint8_t* data, size_t size, size_t offset) {
    if (data == NULL) {
        their_descriptor.size = offset;
        their_descriptor.conn_idx = hogp_index(hogp);
        their_descriptor.vid = device_vid[their_descriptor.conn_idx];
        their_descriptor.pid = device_pid[their_descriptor.conn_idx];
        CHK(k_msgq_put(&descriptor_q, &their_descriptor, K_NO_WAIT));
        return;
    }

    memcpy(their_descriptor.data + offset, data, size);

    bt_hogp_map_read(hogp, hogp_map_read_cb, offset + size, K_NO_WAIT);
}

struct find_bond_t {
    bt_addr_le_t addr;
    uint8_t i;
    uint8_t found_idx;
};

static void find_bond_cb(const struct bt_bond_info* info, void* user_data) {
    struct find_bond_t* find_bond = (struct find_bond_t*) user_data;
    find_bond->i++;
    if (bt_addr_le_eq(&find_bond->addr, &info->addr)) {
        find_bond->found_idx = find_bond->i;
    }
}

static void hogp_ready_work_fn(struct k_work* work) {
    struct bt_hogp_rep_info* rep = NULL;
    struct hogp_ready_type item;

    while (!k_msgq_get(&hogp_ready_q, &item, K_NO_WAIT)) {
        LOG_INF("hogp_ready");

        struct find_bond_t find_bond = {
            .i = 0,
            .found_idx = 0,
        };
        bt_addr_le_copy(&find_bond.addr, bt_conn_get_dst(bt_hogp_conn(item.hogp)));
        bt_foreach_bond(BT_ID_DEFAULT, find_bond_cb, &find_bond);
        LOG_DBG("found bond idx: %d", find_bond.found_idx);
        uint8_t conn_idx = bt_conn_index(bt_hogp_conn(item.hogp));
        // The bond slot is the device's (virtual) hub port.
        device_connected_callback(conn_idx << 8, device_vid[conn_idx], device_pid[conn_idx], legacy_hub_port_path(find_bond.found_idx));

        while (NULL != (rep = bt_hogp_rep_next(item.hogp, rep))) {
            if (bt_hogp_rep_type(rep) == BT_HIDS_REPORT_TYPE_INPUT) {
                LOG_DBG("subscribing to report ID: %u", bt_hogp_rep_id(rep));
                CHK(bt_hogp_rep_subscribe(item.hogp, rep, hogp_notify_cb));
            }
        }

        CHK(bt_hogp_map_read(item.hogp, hogp_map_read_cb, 0, K_NO_WAIT));
    }
}
static K_WORK_DEFINE(hogp_ready_work, hogp_ready_work_fn);

static void hogp_ready_cb(struct bt_hogp* hogp) {
    struct hogp_ready_type q_item = { .hogp = hogp };
    CHK(k_msgq_put(&hogp_ready_q, &q_item, K_NO_WAIT));
    k_work_submit(&hogp_ready_work);
}

static void hogp_prep_error_cb(struct bt_hogp* hogp, int err) {
    LOG_ERR("err=%d", err);
}

static const struct bt_hogp_init_params hogp_init_params = {
    .ready_cb = hogp_ready_cb,
    .prep_error_cb = hogp_prep_error_cb,
};

static void auth_cancel(struct bt_conn* conn) {
    char addr[BT_ADDR_LE_STR_LEN];
    bt_addr_le_to_str(bt_conn_get_dst(conn), addr, sizeof(addr));
    LOG_WRN("%s", addr);
}

// These come in on Bluetooth's own thread, which doesn't have the stack for
// formatting messages, so we log them from the system work queue.
static void pairing_result_work_fn(struct k_work* work) {
    struct pairing_result_type item;
    while (!k_msgq_get(&pairing_result_q, &item, K_NO_WAIT)) {
        char addr[BT_ADDR_LE_STR_LEN];
        bt_addr_le_to_str(&item.addr, addr, sizeof(addr));
        if (item.failed) {
            log_message(LogType::GENERAL, "Pairing with %s failed (%d)", addr, item.reason);
        } else {
            log_message(LogType::GENERAL, "Paired with %s", addr);
        }
    }
}
static K_WORK_DEFINE(pairing_result_work, pairing_result_work_fn);

static void queue_pairing_result(struct bt_conn* conn, bool failed, uint8_t reason) {
    struct pairing_result_type item = { .failed = failed, .reason = reason };
    bt_addr_le_copy(&item.addr, bt_conn_get_dst(conn));
    CHK(k_msgq_put(&pairing_result_q, &item, K_NO_WAIT));
    k_work_submit(&pairing_result_work);
}

static void pairing_complete(struct bt_conn* conn, bool bonded) {
    char addr[BT_ADDR_LE_STR_LEN];
    bt_addr_le_to_str(bt_conn_get_dst(conn), addr, sizeof(addr));
    LOG_INF("%s, bonded=%d", addr, bonded);
    queue_pairing_result(conn, false, 0);
}

static void pairing_failed(struct bt_conn* conn, enum bt_security_err reason) {
    char addr[BT_ADDR_LE_STR_LEN];
    bt_addr_le_to_str(bt_conn_get_dst(conn), addr, sizeof(addr));
    LOG_ERR("%s, reason %d", addr, reason);
    queue_pairing_result(conn, true, reason);
}

static struct bt_conn_auth_cb conn_auth_callbacks = {
    .cancel = auth_cancel,
};

static struct bt_conn_auth_info_cb conn_auth_info_callbacks = {
    .pairing_complete = pairing_complete,
    .pairing_failed = pairing_failed
};

static int set_report_cb(const struct device* dev, const uint8_t type, const uint8_t id, const uint16_t len, const uint8_t* const data) {
    if ((dev == hid_dev1) && !config_interface_enabled) {
        return -ENOTSUP;
    }
    LOG_INF("report_id=%d, report_type=%d, len=%d", id, type, len);
    LOG_HEXDUMP_DBG(data, len, "");

    // If the report has an ID, it's also the first byte of the data.
    struct set_report_type buf;
    if ((id > 0) && (len > 0)) {
        if ((dev == hid_dev0) && set_report0_synchronous(id)) {
            handle_set_report0(id, data + 1, len - 1);
        } else {
            if (dev == hid_dev0) {
                buf.interface = 0;
            } else if (dev == hid_dev1) {
                buf.interface = 1;
                k_mutex_lock(&get_report_mutex, K_FOREVER);
                get_report_response_ready = false;
                k_mutex_unlock(&get_report_mutex);
            }
            buf.report_id = id;
            buf.len = MIN(len - 1, sizeof(buf.data));
            memcpy(buf.data, data + 1, buf.len);
            CHK(k_msgq_put(&set_report_q, &buf, K_NO_WAIT));
        }
    } else {
        LOG_ERR("no report ID?");
    }

    return 0;
}

static int get_report_cb(const struct device* dev, const uint8_t type, const uint8_t id, const uint16_t len, uint8_t* const data) {
    if ((dev == hid_dev1) && !config_interface_enabled) {
        return -ENOTSUP;
    }
    LOG_INF("report_id=%d, report_type=%d, len=%d", id, type, len);

    // data is only as big as the host asked for
    uint8_t buf[CONFIG_REPORT_SIZE + 1];
    uint16_t buf_len = 0;

    buf[0] = id;
    if (dev == hid_dev0) {
        buf_len = handle_get_report0(id, buf + 1, CONFIG_SIZE);
    } else if (dev == hid_dev1) {
        k_mutex_lock(&get_report_mutex, K_FOREVER);
        if (get_report_response_ready) {
            memcpy(buf + 1, get_report_buf, CONFIG_REPORT_SIZE);
            buf_len = CONFIG_REPORT_SIZE;
        } else {
            LOG_INF("response not ready");
            buf_len = 0;
        }
        get_report_response_ready = false;
        k_mutex_unlock(&get_report_mutex);
    }
    buf_len++;

    buf_len = MIN(buf_len, len);
    memcpy(data, buf, buf_len);

    return buf_len;
}

static void output_report_cb0(const struct device* dev, const uint16_t len, const uint8_t* const data) {
    static struct report_type buf;
    buf.interface = OUR_OUT_INTERFACE;
    buf.report_id = 0;
    buf.len = MIN(len, sizeof(buf.data));
    memcpy(buf.data, data, buf.len);
    CHK(k_msgq_put(&report_q, &buf, K_NO_WAIT));
}

static void input_report_done_cb0(const struct device* dev, const uint8_t* const report) {
    k_sem_give(&usb_sem0);
}

static void input_report_done_cb1(const struct device* dev, const uint8_t* const report) {
    k_sem_give(&usb_sem1);
}

static atomic_t config_iface_ready = ATOMIC_INIT(0);

static void iface_ready_cb1(const struct device* dev, const bool ready) {
    atomic_set(&config_iface_ready, ready);
}

static void sof_cb0(const struct device* dev);

static const struct hid_device_ops ops0 = {
    .get_report = get_report_cb,
    .set_report = set_report_cb,
    .input_report_done = input_report_done_cb0,
    .output_report = output_report_cb0,
    .sof = sof_cb0,
};

static const struct hid_device_ops ops1 = {
    .iface_ready = iface_ready_cb1,
    .get_report = get_report_cb,
    .set_report = set_report_cb,
    .input_report_done = input_report_done_cb1,
};

// Reports are sent straight from these buffers, they have to stay untouched until
// input_report_done is called. The semaphores make sure there's only one report
// in flight per interface.
UDC_STATIC_BUF_DEFINE(report_buf0, 64);
UDC_STATIC_BUF_DEFINE(report_buf1, 64);

static bool do_send_report(uint8_t interface, const uint8_t* report_with_id, uint8_t len) {
    if (report_with_id[0] == 0) {
        report_with_id++;
        len--;
    }
    if (interface == 0) {
        memcpy(report_buf0, report_with_id, MIN(len, sizeof(report_buf0)));
        return CHK(hid_device_submit_report(hid_dev0, MIN(len, sizeof(report_buf0)), report_buf0));
    }
    if (interface == 1) {
        memcpy(report_buf1, report_with_id, MIN(len, sizeof(report_buf1)));
        return CHK(hid_device_submit_report(hid_dev1, MIN(len, sizeof(report_buf1)), report_buf1));
    }
    return false;
}

static void button_init() {
    if (!device_is_ready(button.port)) {
        LOG_ERR("button device %s is not ready", button.port->name);
        return;
    }

    if (!CHK(gpio_pin_configure_dt(&button, GPIO_INPUT | GPIO_PULL_UP | GPIO_ACTIVE_LOW))) {
        return;
    }

    if (!CHK(gpio_pin_interrupt_configure_dt(&button, GPIO_INT_EDGE_BOTH))) {
        return;
    }

    gpio_init_callback(&button_cb_data, button_cb, BIT(button.pin));
    gpio_add_callback(button.port, &button_cb_data);
}

static void leds_init() {
    if (device_is_ready(led0.port)) {
        CHK(gpio_pin_configure_dt(&led0, GPIO_OUTPUT));
        gpio_pin_set_dt(&led0, false);
    } else {
        LOG_ERR("led0 device %s is not ready", led0.port->name);
    }

    if (device_is_ready(led1.port)) {
        CHK(gpio_pin_configure_dt(&led1, GPIO_OUTPUT));
        gpio_pin_set_dt(&led1, false);
    } else {
        LOG_ERR("led1 device %s is not ready", led1.port->name);
    }
}

#if defined(CONFIG_SOC_NRF52840)
#define USB_MANUFACTURER "nRF52840"
#elif defined(CONFIG_SOC_NRF54LM20A)
#define USB_MANUFACTURER "nRF54LM20A"
#else
#define USB_MANUFACTURER CONFIG_SOC
#endif

USBD_DEVICE_DEFINE(usbd, DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0)), 0xCAFE, 0xBAF2);

USBD_DESC_LANG_DEFINE(desc_lang);
USBD_DESC_MANUFACTURER_DEFINE(desc_manufacturer, USB_MANUFACTURER);
// "HID Remapper XXXX" like on RP2040, XXXX from the device ID (set_product_string()).
// USBD_DESC_PRODUCT_DEFINE() would make the string const.
#define PRODUCT_STRING "HID Remapper XXXX"
static uint8_t product_string[] = PRODUCT_STRING;
static struct usbd_desc_node desc_product = {
    .str = {
        .utype = USBD_DUT_STRING_PRODUCT,
        .ascii7 = true,
    },
    .ptr = product_string,
    .bLength = USB_STRING_DESCRIPTOR_LENGTH(PRODUCT_STRING),
    .bDescriptorType = USB_DESC_STRING,
};
USBD_DESC_SERIAL_NUMBER_DEFINE(desc_serial_number);

USBD_CONFIGURATION_DEFINE(fs_config, 0, 50, NULL);  // 50*2 mA = 100 mA
USBD_CONFIGURATION_DEFINE(hs_config, 0, 50, NULL);

static void sof_cb0(const struct device* dev) {
    // On high speed there's a SOF every 125 us microframe, we want a 1 ms tick.
    static uint8_t microframe = 0;
    if (USBD_SUPPORTS_HIGH_SPEED && (usbd_bus_speed(&usbd) == USBD_SPEED_HS) && (++microframe % 8 != 0)) {
        return;
    }
    atomic_set_bit(tick_pending, 0);
}

// We enable USB both on startup and on USBD_MSG_VBUS_READY, in either order,
// so the second attempt failing with -EALREADY is fine.
static void enable_usb(struct usbd_context* const ctx) {
    int err = usbd_enable(ctx);
    if (err && (err != -EALREADY)) {
        LOG_ERR("usbd_enable() returned %d", err);
    }
}

// VBUS messages come in on the system work queue, but we enable and disable USB
// from the main thread, so that it never happens in two threads at once. (On the
// nRF54L, VBUS ready can come while the main thread is still in usbd_enable() at
// startup, and two of them at the same time crash.)
enum : int {
    VBUS_READY_BIT,
    VBUS_REMOVED_BIT,
};
static ATOMIC_DEFINE(vbus_events, 2);

static void usbd_msg_cb(struct usbd_context* const ctx, const struct usbd_msg* msg) {
    switch (msg->type) {
        case USBD_MSG_VBUS_READY:
            LOG_INF("VBUS ready");
            atomic_clear_bit(vbus_events, VBUS_REMOVED_BIT);
            atomic_set_bit(vbus_events, VBUS_READY_BIT);
            break;
        case USBD_MSG_VBUS_REMOVED:
            LOG_INF("VBUS removed");
            atomic_clear_bit(vbus_events, VBUS_READY_BIT);
            atomic_set_bit(vbus_events, VBUS_REMOVED_BIT);
            break;
        case USBD_MSG_CONFIGURATION:
            // The host starts over (like tud_mount_cb() on the RP2040).
            reset_resolution_multiplier();
            break;
        default:
            break;
    }
}

static void handle_vbus_events() {
    if (atomic_test_and_clear_bit(vbus_events, VBUS_READY_BIT)) {
        enable_usb(&usbd);
    }
    if (atomic_test_and_clear_bit(vbus_events, VBUS_REMOVED_BIT)) {
        CHK(usbd_disable(&usbd));
    }
}

static void descriptor_init() {
    if ((our_descriptor_number == CUSTOM_DESCRIPTOR_NUMBER) && !activate_custom_descriptor()) {
        our_descriptor_number = 0;
    }
    our_descriptor = get_our_descriptor(our_descriptor_number);
    if ((our_descriptor->vid != 0) && (our_descriptor->pid != 0)) {
        CHK(usbd_device_set_vid(&usbd, our_descriptor->vid));
        CHK(usbd_device_set_pid(&usbd, our_descriptor->pid));
    }
}

static bool add_configuration(enum usbd_speed speed, struct usbd_config_node* config) {
    return CHK(usbd_add_configuration(&usbd, speed, config)) &&
           CHK(usbd_register_class(&usbd, "hid_0", speed, 1)) &&
           (!config_interface_enabled || CHK(usbd_register_class(&usbd, "hid_1", speed, 1))) &&
           CHK(usbd_device_set_code_triple(&usbd, speed, 0, 0, 0));
}

static void set_product_string() {
    static const char id_chars[33] = "0123456789ABCDEFGHIJKLMNOPQRSTUV";
    uint8_t device_id[16];
    uint32_t hash = 0;

    ssize_t length = hwinfo_get_device_id(device_id, sizeof(device_id));
    if (length > 0) {
        hash = sys_hash32(device_id, length);
    } else {
        LOG_ERR("hwinfo_get_device_id() returned %d", (int) length);
    }

    uint8_t* id = product_string + sizeof(product_string) - 1 - 4;
    for (int i = 0; i < 4; i++) {
        id[i] = id_chars[(hash >> (i * 5)) & 0x1F];
    }
}

static void usb_init() {
    set_product_string();

    if (!device_is_ready(hid_dev0) || !device_is_ready(hid_dev1)) {
        LOG_ERR("HID devices not ready");
        return;
    }

    if (!CHK(hid_device_register(hid_dev0, our_descriptor->descriptor, our_descriptor->descriptor_length, &ops0)) ||
        (config_interface_enabled && !CHK(hid_device_register(hid_dev1, config_report_descriptor, config_report_descriptor_length, &ops1)))) {
        return;
    }

    if (!CHK(usbd_add_descriptor(&usbd, &desc_lang)) ||
        !CHK(usbd_add_descriptor(&usbd, &desc_manufacturer)) ||
        !CHK(usbd_add_descriptor(&usbd, &desc_product)) ||
        !CHK(usbd_add_descriptor(&usbd, &desc_serial_number))) {
        return;
    }

    if (USBD_SUPPORTS_HIGH_SPEED && (usbd_caps_speed(&usbd) == USBD_SPEED_HS)) {
        if (!add_configuration(USBD_SPEED_HS, &hs_config)) {
            return;
        }
    }

    if (!add_configuration(USBD_SPEED_FS, &fs_config)) {
        return;
    }

    usbd_self_powered(&usbd, false);

    if (!CHK(usbd_msg_register_cb(&usbd, usbd_msg_cb))) {
        return;
    }

    if (!CHK(usbd_init(&usbd))) {
        return;
    }

    // udc_nrf only reports VBUS when it changes, so if it's already present
    // when we start (e.g. when the UF2 bootloader starts us after flashing),
    // we never get USBD_MSG_VBUS_READY. We're always USB powered anyway.
    enable_usb(&usbd);
}

static void bt_init() {
    for (int i = 0; i < CONFIG_BT_MAX_CONN; i++) {
        bt_hogp_init(&hogps[i], &hogp_init_params);
    }

    if (!CHK(bt_conn_auth_cb_register(&conn_auth_callbacks))) {
        return;
    }

    if (!CHK(bt_conn_auth_info_cb_register(&conn_auth_info_callbacks))) {
        return;
    }

    CHK(bt_enable(NULL));
}

// The config from before the protobuf config, if there is one. It's only
// read at boot, to import it when there's no protobuf config yet.
static uint8_t* legacy_config = nullptr;

static int remapper_settings_set(const char* name, size_t len, settings_read_cb read_cb, void* cb_arg) {
    LOG_INF("len=%zu", len);

    if (len != PERSISTED_CONFIG_SIZE) {
        return -EINVAL;
    }

    if (legacy_config == nullptr) {
        legacy_config = new uint8_t[PERSISTED_CONFIG_SIZE];
    }
    int bytes_read = read_cb(cb_arg, legacy_config, len);

    if (bytes_read < 0) {
        return bytes_read;
    }

    if (bytes_read != PERSISTED_CONFIG_SIZE) {
        return -EINVAL;
    }

    return 0;
}

static struct settings_handler our_settings_handlers = {
    .name = "remapper",
    .h_set = remapper_settings_set,
};

void reset_to_bootloader() {
#if defined(CONFIG_BUILD_OUTPUT_UF2) && defined(CONFIG_RETAINED_MEM_NRF_GPREGRET)
    const struct device* gpregret_dev = DEVICE_DT_GET(DT_NODELABEL(gpregret1));

    // https://github.com/adafruit/Adafruit_nRF52_Bootloader/blob/master/src/main.c#L116
    const uint8_t DFU_MAGIC_UF2_RESET = 0x57;

    // The bootloader sees the magic value after the reboot and enters UF2 mode.
    if (CHK(retained_mem_write(gpregret_dev, 0, &DFU_MAGIC_UF2_RESET, 1))) {
        sys_reboot(SYS_REBOOT_WARM);
    }
#else
    LOG_WRN("no UF2 bootloader on this board");
#endif
}

void reset_device() {
    sys_reboot(SYS_REBOOT_COLD);
}

// GPREGRET2 survives a reboot, but not a power cycle. (The UF2 bootloader uses
// GPREGRET1.)
#define UNLOCK_FLAG_MAGIC 0x4C

void reboot_unlocked() {
    const uint8_t magic = UNLOCK_FLAG_MAGIC;
    if (CHK(retained_mem_write(DEVICE_DT_GET(DT_NODELABEL(gpregret2)), 0, &magic, 1))) {
        sys_reboot(SYS_REBOOT_WARM);
    }
}

bool take_unlock_flag() {
    const struct device* gpregret = DEVICE_DT_GET(DT_NODELABEL(gpregret2));
    uint8_t value = 0;
    bool set = CHK(retained_mem_read(gpregret, 0, &value, 1)) && (value == UNLOCK_FLAG_MAGIC);
    value = 0;
    CHK(retained_mem_write(gpregret, 0, &value, 1));
    return set;
}

void pair_new_device() {
    peers_only = false;
    k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));
}

void clear_bonds() {
    k_work_submit(&clear_bonds_work);
}

void my_mutexes_init() {
    for (int i = 0; i < (int8_t) MutexId::N; i++) {
        k_mutex_init(&mutexes[i]);
    }
    k_mutex_init(&get_report_mutex);
}

void my_mutex_enter(MutexId id) {
    k_mutex_lock(&mutexes[(uint8_t) id], K_FOREVER);
}

void my_mutex_exit(MutexId id) {
    k_mutex_unlock(&mutexes[(uint8_t) id]);
}

uint64_t get_time() {
    return k_uptime_get() * 1000;  // XXX precision?
}

void interval_override_updated() {
}

void queue_out_report(uint16_t interface, uint8_t report_id, const uint8_t* buffer, uint8_t len) {
    // TODO
}

void queue_set_feature_report(uint16_t interface, uint8_t report_id, const uint8_t* buffer, uint8_t len) {
    // TODO
}

void queue_get_feature_report(uint16_t interface, uint8_t report_id, uint8_t len) {
    // TODO
}

void set_gpio_inout_masks(uint32_t in_mask, uint32_t out_mask) {
}

uint32_t get_gpio_valid_pins_mask() {
    return 0;
}

// These aren't inlined into main(), so that what they have on the stack is
// gone when the config is decoded (which takes most of the 2 KB main stack)
// and when the main loop runs.
static __attribute__((noinline)) void init_before_config() {
    my_mutexes_init();
    button_init();
    leds_init();
    bt_init();
    CHK(settings_subsys_init());
    CHK(settings_register(&our_settings_handlers));
    settings_load();
}

static __attribute__((noinline)) void init_after_config() {
    descriptor_init();
    usb_init();
    scan_init();
    parse_our_descriptor();
    set_mapping_from_config();
}

int main() {
    LOG_INF("HID Remapper %s %s", REMAPPER_BOARD, GIT_DESCRIBE);

    init_before_config();
    config_pb_init(legacy_config);
    delete[] legacy_config;
    legacy_config = nullptr;
    init_after_config();

    k_work_reschedule(&scan_start_work, K_MSEC(SCAN_DELAY_MS));

    // Static, so that what main() calls has the stack to itself
    // (decoding a config takes most of it).
    static struct report_type incoming_report;
    static struct descriptor_type incoming_descriptor;
    struct disconnected_type disconnected_item;
    static struct set_report_type set_report_item;
    static uint8_t get_report_tmp_buf[64];
    bool process_pending = false;
    bool get_report_response_pending = false;

    malloc_guard_arm();
    while (true) {
        malloc_guard_report();
        if (!process_pending && !k_msgq_get(&report_q, &incoming_report, K_NO_WAIT)) {
            handle_received_report(incoming_report.data, incoming_report.len, (uint16_t) incoming_report.interface, incoming_report.report_id);
            process_pending = true;
        }
        if (atomic_test_and_clear_bit(tick_pending, 0)) {
            process_mapping();
            if (config_pb_mapping_processed()) {
                // the response that wasn't ready when the command came
                get_report_response_pending = true;
            }
            process_pending = false;
        }
        if (!k_sem_take(&usb_sem0, K_NO_WAIT)) {
            if (!send_report(do_send_report)) {
                k_sem_give(&usb_sem0);
            }
        }
        if (!k_sem_take(&usb_sem1, K_NO_WAIT)) {
            if (!(atomic_get(&config_iface_ready) && send_log_report(do_send_report)) &&
                !send_monitor_report(do_send_report)) {
                k_sem_give(&usb_sem1);
            }
        }

        if (!k_msgq_get(&set_report_q, &set_report_item, K_NO_WAIT)) {
            if (set_report_item.interface == 0) {
                handle_set_report0(set_report_item.report_id, set_report_item.data, set_report_item.len);
            }
            if (set_report_item.interface == 1) {
                handle_set_report1(set_report_item.report_id, set_report_item.data, set_report_item.len);
                get_report_response_pending = true;
            }
        }
        if (get_report_response_pending) {
            get_report_response_pending = false;
            uint16_t ret = handle_get_report1(REPORT_ID_CONFIG, get_report_tmp_buf, sizeof(get_report_tmp_buf));
            if (ret > 0) {
                k_mutex_lock(&get_report_mutex, K_FOREVER);
                get_report_response_ready = true;
                memcpy(get_report_buf, get_report_tmp_buf, sizeof(get_report_buf));
                k_mutex_unlock(&get_report_mutex);
            }
        }

        while (!k_msgq_get(&disconnected_q, &disconnected_item, K_NO_WAIT)) {
            LOG_INF("device_disconnected_callback conn_idx=%d", disconnected_item.conn_idx);
            device_disconnected_callback(disconnected_item.conn_idx);
        }

        while (!k_msgq_get(&descriptor_q, &incoming_descriptor, K_NO_WAIT)) {
            LOG_HEXDUMP_DBG(incoming_descriptor.data, incoming_descriptor.size, "incoming_descriptor");
            parse_descriptor(incoming_descriptor.vid, incoming_descriptor.pid, incoming_descriptor.data, incoming_descriptor.size, incoming_descriptor.conn_idx << 8, 0);
        }

        handle_vbus_events();

        if (resume_pending) {
            resume_pending = false;
            suspended = false;
        }
        if (config_updated) {
            bool fits = set_mapping_from_config();
            config_updated = false;
            config_pb_mappings_set(fits);
        }

        if (their_descriptor_updated) {
            update_their_descriptor_derivates();
            their_descriptor_updated = false;
        }

        // without this sleep, some devices won't pair; some thread priority issue?
        k_sleep(K_USEC(1));  // XXX
    }

    return 0;
}
