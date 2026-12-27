// Config interface commands for the protobuf config: blob transfer of
// Config (read/write) and DeviceInfo (read-only).

#include <cstdio>
#include <cstring>

#ifdef __ZEPHYR__
#include <zephyr/sys/reboot.h>
#else
#include <hardware/watchdog.h>
#endif
#include <pb_encode.h>

#include "config.pb.h"
#include "config_pb.h"
#include "crc.h"
#include "git_describe.h"
#include "globals.h"
#ifdef HW_PIN_OVERRIDES
#include "hardware_config.h"
#endif
#include "our_descriptor.h"
#include "platform.h"
#include "remapper.h"

enum class BlobId : uint8_t {
    CONFIG = 0,
    DEVICE_INFO = 1,
    HARDWARE_CONFIG = 2,
};

enum class Status : uint8_t {
    UNKNOWN = 0,  // so that an all-zero response doesn't read as success
    OK = 1,
    BAD_BLOB_ID = 2,
    TOO_BIG = 3,
    BAD_OFFSET = 4,
    CRC_MISMATCH = 5,
    DECODE_ERROR = 6,
    INVALID = 7,
    READ_ONLY = 8,
    NOTHING_TO_PERSIST = 9,
    NOT_WRITABLE = 10,
    BAD_COMMAND = 11,
    NEWER_VERSION = 12,
    CONFIG_TOO_BIG = 13,
};

#define RESPONSE_DATA_SIZE (CONFIG_REPORT_SIZE - 4)
#define WRITE_CHUNK_MAX 52
#define SET_REGISTERS_MAX 9
#define DEVICE_INFO_MAX_SIZE 2048
#define COMPAT_VERSION 1

static Status status = Status::UNKNOWN;

// A WRITE_COMMIT or PERSIST waiting for set_mapping_from_config() (see
// config_pb_mapping_processed()). Until then it has no response, the host retries.
static bool response_pending = false;
// The running config is to be persisted once set_mapping_from_config() and
// then process_mapping() have run with it.
static bool persist_pending = false;
// set_mapping_from_config() has run, process_mapping() hasn't yet.
static bool mappings_set = false;

static const uint8_t* read_data = nullptr;
static uint32_t read_length = 0;
static uint32_t read_crc = 0;
static uint32_t read_offset = 0;

static uint8_t device_info_buf[DEVICE_INFO_MAX_SIZE];

// Which blob the write in progress is for.
static BlobId write_blob = BlobId::CONFIG;

// The slots a blob is stored in, or nullptr if this build doesn't have it.
static SlotPair* blob_slots(BlobId blob) {
    switch (blob) {
        case BlobId::CONFIG:
            return &config_slots();
#ifdef HW_PIN_OVERRIDES
        case BlobId::HARDWARE_CONFIG:
            return &hardware_slots();
#endif
        default:
            return nullptr;
    }
}

static uint32_t get_u32(const uint8_t* p) {
    uint32_t v;
    memcpy(&v, p, sizeof(v));
    return v;
}

static uint16_t get_u16(const uint8_t* p) {
    uint16_t v;
    memcpy(&v, p, sizeof(v));
    return v;
}

static void put_u32(uint8_t* p, uint32_t v) {
    memcpy(p, &v, sizeof(v));
}

static Status from_storage(StorageResult r) {
    switch (r) {
        case StorageResult::OK:
            return Status::OK;
        case StorageResult::TOO_BIG:
            return Status::TOO_BIG;
        case StorageResult::BAD_OFFSET:
            return Status::BAD_OFFSET;
        case StorageResult::CRC_MISMATCH:
            return Status::CRC_MISMATCH;
        case StorageResult::NOT_WRITABLE:
            return Status::NOT_WRITABLE;
        case StorageResult::NOTHING_TO_PERSIST:
            return Status::NOTHING_TO_PERSIST;
    }
    return Status::UNKNOWN;
}

// DeviceInfo

// Leave room for the fields after the usage lists.
#define USAGE_LIST_RESERVE 384
// A UsageRange takes at least 9 bytes (the submessage's tag and length, the fixed32 usage
// with its tag, a count of at least 1 with its tag), so the lists run out of room before
// they run out of ranges.
static_assert(USAGE_RLE_MAX * 9 > DEVICE_INFO_MAX_SIZE - USAGE_LIST_RESERVE);

struct usage_list_arg_t {
    const usage_rle_list_t* list;
    bool* truncated;
};

static bool encode_usage_ranges(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    auto* a = (const usage_list_arg_t*) *arg;
    for (auto const& range : *a->list) {
        if (stream->max_size - stream->bytes_written < USAGE_LIST_RESERVE) {
            *a->truncated = true;
            break;
        }
        hid_remapper_UsageRange r = hid_remapper_UsageRange_init_zero;
        r.usage = range.usage;
        r.count = range.count;
        if (range.tlc != 0) {
            r.has_collection = true;
            r.collection = tlc_usage(range.tlc);
        }
        if (!pb_encode_tag_for_field(stream, field) ||
            !pb_encode_submessage(stream, hid_remapper_UsageRange_fields, &r)) {
            return false;
        }
    }
    return true;
}

static bool encode_connected_devices(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    for (auto const& device : get_connected_devices()) {
        hid_remapper_ConnectedDevice d = hid_remapper_ConnectedDevice_init_zero;
        d.port = device.port;
        d.vendor_id = device.vid;
        d.product_id = device.pid;
        if (!pb_encode_tag_for_field(stream, field) ||
            !pb_encode_submessage(stream, hid_remapper_ConnectedDevice_fields, &d)) {
            return false;
        }
    }
    return true;
}

static bool encode_device_info(uint32_t* length) {
    static hid_remapper_DeviceInfo info;
    info = hid_remapper_DeviceInfo_init_zero;
    bool truncated = false;

    info.compat_version = COMPAT_VERSION;
#if defined(CONFIG_SOC_SERIES_NRF54L) || defined(CONFIG_SOC_SERIES_NRF54LX)
    info.platform = hid_remapper_Platform_PLATFORM_NRF54L;
#elif defined(CONFIG_SOC_NRF52840)
    info.platform = hid_remapper_Platform_PLATFORM_NRF52840;
#elif PICO_RP2350
    info.platform = hid_remapper_Platform_PLATFORM_RP2350;
#else
    info.platform = hid_remapper_Platform_PLATFORM_RP2040;
#endif
    info.variant = REMAPPER_VARIANT;
    strncpy(info.board, REMAPPER_BOARD, sizeof(info.board) - 1);
    strncpy(info.build_id, GIT_DESCRIBE, sizeof(info.build_id) - 1);

    info.features[info.features_count++] = hid_remapper_Feature_FEATURE_COLLECTIONS;
    info.features[info.features_count++] = hid_remapper_Feature_FEATURE_MONITOR;
    if (get_gpio_valid_pins_mask() != 0) {
        info.features[info.features_count++] = hid_remapper_Feature_FEATURE_GPIO;
    }
    if (REMAPPER_VARIANT == hid_remapper_Variant_VARIANT_BLUETOOTH) {
        info.features[info.features_count++] = hid_remapper_Feature_FEATURE_PAIRING;
    }
#ifdef HW_PIN_OVERRIDES
    info.features[info.features_count++] = hid_remapper_Feature_FEATURE_HARDWARE_CONFIG;
    info.has_hardware_defaults = true;
    hardware_config_to_message(hw_defaults, &info.hardware_defaults);
    info.has_hardware_effective = true;
    hardware_config_to_message(hw_effective, &info.hardware_effective);
    info.max_usb_host_ports = hardware_config_max_usb_ports();
#endif

    info.max_config_size = config_slots().max_length();
    info.layer_count = NLAYERS;
    info.max_macros = MAX_MACROS;
    info.max_expressions = MAX_EXPRESSIONS;
    info.max_registers = MAX_REGISTERS;

    usage_list_arg_t our_arg = { .list = &our_usages_rle, .truncated = &truncated };
    usage_list_arg_t their_arg = { .list = &their_usages_rle, .truncated = &truncated };
    info.our_usages.funcs.encode = encode_usage_ranges;
    info.our_usages.arg = &our_arg;
    info.their_usages.funcs.encode = encode_usage_ranges;
    info.their_usages.arg = &their_arg;
    info.connected_devices.funcs.encode = encode_connected_devices;

    // usage_lists_truncated comes after the lists in field order, so it's
    // only known once they're written: encode, and if they got cut short,
    // encode again with the flag set (the second pass truncates the same way).
    pb_ostream_t stream = pb_ostream_from_buffer(device_info_buf, sizeof(device_info_buf));
    if (!pb_encode(&stream, hid_remapper_DeviceInfo_fields, &info)) {
        printf("device info: encode failed: %s\n", PB_GET_ERROR(&stream));
        return false;
    }
    if (truncated) {
        info.usage_lists_truncated = true;
        stream = pb_ostream_from_buffer(device_info_buf, sizeof(device_info_buf));
        if (!pb_encode(&stream, hid_remapper_DeviceInfo_fields, &info)) {
            printf("device info: encode failed: %s\n", PB_GET_ERROR(&stream));
            return false;
        }
    }

    *length = stream.bytes_written;
    return true;
}

// Commands

bool config_pb_is_action_command(ConfigCommand command) {
    switch (command) {
        case ConfigCommand::RESET_INTO_BOOTSEL:
        case ConfigCommand::SUSPEND:
        case ConfigCommand::RESUME:
        case ConfigCommand::PAIR_NEW_DEVICE:
        case ConfigCommand::CLEAR_BONDS:
        case ConfigCommand::SET_MONITOR_ENABLED:
            return true;
        default:
            return false;
    }
}

static void read_begin(BlobId blob) {
    read_data = nullptr;
    read_length = 0;
    read_crc = 0;

    switch (blob) {
        case BlobId::CONFIG:
        case BlobId::HARDWARE_CONFIG: {
            SlotPair* slots = blob_slots(blob);
            if (slots == nullptr) {
                status = Status::BAD_BLOB_ID;
                break;
            }
            read_data = slots->running_data();
            read_length = slots->running_length();
            read_crc = slots->running_crc();
            status = Status::OK;
            break;
        }
        case BlobId::DEVICE_INFO: {
            uint32_t length;
            if (encode_device_info(&length)) {
                read_data = device_info_buf;
                read_length = length;
                read_crc = crc32(device_info_buf, length);
                status = Status::OK;
            } else {
                status = Status::INVALID;
            }
            break;
        }
        default:
            status = Status::BAD_BLOB_ID;
            break;
    }
}

// Go back to the persisted config: the running config's bytes were overwritten
// by a failed write (only possible after an unpersisted commit), or it doesn't fit.
static void reload_running_config() {
    SlotPair& slots = config_slots();
    if (apply_config_pb(slots.running_data(), slots.running_length(), false) != ApplyConfigResult::OK) {
        apply_config_pb(nullptr, 0, false);  // defaults
    }
    config_updated = true;
    reset_state();
}

// Hardware config only takes effect at boot, so it's always persisted.
static void write_commit_hardware(uint32_t crc) {
#ifdef HW_PIN_OVERRIDES
    SlotPair& slots = hardware_slots();
    StorageResult r = slots.write_finish(crc);
    if (r != StorageResult::OK) {
        status = from_storage(r);
        slots.abort();
        return;
    }
    if (!hardware_config_valid(slots.written_data(), slots.written_length())) {
        status = Status::INVALID;
        slots.abort();
        return;
    }
    status = from_storage(slots.commit(true));
#else
    status = Status::BAD_BLOB_ID;
#endif
}

static void write_commit(uint32_t crc, uint8_t flags) {
    if (write_blob == BlobId::HARDWARE_CONFIG) {
        write_commit_hardware(crc);
        return;
    }

    SlotPair& slots = config_slots();

    StorageResult r = slots.write_finish(crc);
    if (r != StorageResult::OK) {
        status = from_storage(r);
        if (slots.abort()) {
            reload_running_config();
        }
        return;
    }

    ApplyConfigResult result = apply_config_pb(slots.written_data(), slots.written_length(), false);
    if (result != ApplyConfigResult::OK) {
        if (result == ApplyConfigResult::NEWER_VERSION) {
            status = Status::NEWER_VERSION;
        } else if (result == ApplyConfigResult::TOO_BIG) {
            status = Status::CONFIG_TOO_BIG;
        } else {
            status = Status::DECODE_ERROR;
        }
        if (slots.abort()) {
            reload_running_config();
        }
        return;
    }

    // Not persisted yet: if set_mapping_from_config() crashes with it, the
    // previous config loads after a restart.
    status = from_storage(slots.commit(false));
    persist_pending = (status == Status::OK) && (flags & 0x01);
    response_pending = true;
    config_updated = true;
    reset_state();
}

void config_pb_mappings_set(bool fits) {
    if (!response_pending) {
        return;
    }
    mappings_set = true;
    // Only once: if the persisted config doesn't fit either, nothing is mapped.
    if (!fits && (status == Status::OK)) {
        status = Status::CONFIG_TOO_BIG;
        persist_pending = false;
        config_slots().run_persisted();
        reload_running_config();
    }
}

bool config_pb_mapping_processed() {
    if (!mappings_set) {
        return false;
    }
    mappings_set = false;
    if (persist_pending) {
        status = from_storage(config_slots().persist_running());
        persist_pending = false;
    }
    response_pending = false;
    return true;
}

bool config_pb_handle_command(ConfigCommand command, const uint8_t* data) {
    switch (command) {
        case ConfigCommand::READ_BEGIN:
            read_begin((BlobId) data[0]);
            return true;

        case ConfigCommand::READ_CHUNK:
            read_offset = get_u32(data);
            status = ((read_offset <= read_length) && ((read_data != nullptr) || (read_length == 0)))
                         ? Status::OK
                         : Status::BAD_OFFSET;
            return true;

        case ConfigCommand::WRITE_BEGIN: {
            BlobId blob = (BlobId) data[0];
            uint32_t length = get_u32(data + 1);
            SlotPair* slots = blob_slots(blob);
            if (blob == BlobId::DEVICE_INFO) {
                status = Status::READ_ONLY;
            } else if (slots == nullptr) {
                status = Status::BAD_BLOB_ID;
            } else {
                write_blob = blob;
                status = from_storage(slots->write_begin(length));
            }
            return true;
        }

        case ConfigCommand::WRITE_CHUNK: {
            uint32_t offset = get_u32(data);
            uint8_t len = data[4];
            if (len > WRITE_CHUNK_MAX) {
                status = Status::INVALID;
            } else {
                status = from_storage(blob_slots(write_blob)->write_chunk(offset, data + 5, len));
            }
            return true;
        }

        case ConfigCommand::WRITE_COMMIT:
            write_commit(get_u32(data), data[4]);
            return true;

        case ConfigCommand::PERSIST:
            if (config_updated) {
                // the running config hasn't been through set_mapping_from_config() yet
                status = Status::OK;
                persist_pending = true;
                response_pending = true;
            } else {
                status = from_storage(config_slots().persist_running());
            }
            return true;

        case ConfigCommand::SET_REGISTERS:
            // up to 9 of (u16 register number, i32 value); register 0 means an unused entry
            for (uint8_t i = 0; i < SET_REGISTERS_MAX; i++) {
                const uint8_t* entry = data + i * 6;
                uint16_t number = get_u16(entry);
                if (number != 0) {
                    set_register(number, (int32_t) get_u32(entry + 2));
                }
            }
            return true;

        case ConfigCommand::REBOOT:
#ifdef __ZEPHYR__
            // The request was answered before it got to us.
            sys_reboot(SYS_REBOOT_COLD);
#else
            // after a moment, so the host gets to finish the request
            watchdog_reboot(0, 0, 100);
#endif
            return true;

        default:
            return false;
    }
}

uint16_t config_pb_fill_response(ConfigCommand command, uint8_t* buffer, uint16_t reqlen) {
    if (reqlen < CONFIG_REPORT_SIZE) {
        return 0;
    }
    memset(buffer, 0, CONFIG_REPORT_SIZE);

    switch (command) {
        case ConfigCommand::INVALID_COMMAND:
            buffer[0] = (uint8_t) Status::BAD_COMMAND;
            break;
        case ConfigCommand::READ_BEGIN:
            buffer[0] = (uint8_t) status;
            put_u32(buffer + 1, read_length);
            put_u32(buffer + 5, read_crc);
            break;
        case ConfigCommand::READ_CHUNK: {
            if (status != Status::OK) {
                return 0;
            }
            uint32_t n = read_length - read_offset;
            if (n > RESPONSE_DATA_SIZE) {
                n = RESPONSE_DATA_SIZE;
            }
            if (n > 0) {
                memcpy(buffer, read_data + read_offset, n);
            }
            break;
        }
        case ConfigCommand::WRITE_BEGIN:
        case ConfigCommand::WRITE_CHUNK:
        case ConfigCommand::WRITE_COMMIT:
        case ConfigCommand::PERSIST:
            if (response_pending) {
                return 0;
            }
            buffer[0] = (uint8_t) status;
            break;
        default:
            // action commands have no response
            return 0;
    }

    put_u32(buffer + RESPONSE_DATA_SIZE, crc32(buffer, RESPONSE_DATA_SIZE));
    return CONFIG_REPORT_SIZE;
}
