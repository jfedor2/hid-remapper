#ifndef _OUR_DESCRIPTOR_H_
#define _OUR_DESCRIPTOR_H_

#include <stdint.h>

// Layout of the legacy config commands and responses.
#define CONFIG_SIZE 32
// Size of the config feature report. Legacy commands are shorter (CONFIG_SIZE).
#define CONFIG_REPORT_SIZE 63
#define RESOLUTION_MULTIPLIER 120

#define REPORT_ID_LEDS 98
#define REPORT_ID_MULTIPLIER 99
// In the resolution multiplier feature report: high resolution vertical and horizontal scrolling.
#define V_RESOLUTION_BITMASK (1 << 0)
#define H_RESOLUTION_BITMASK (1 << 2)
#define REPORT_ID_CONFIG 100
#define REPORT_ID_MONITOR 101
#define REPORT_ID_LOG 102

// Built-in descriptors, plus one the user defines.
#define NOUR_BUILTIN_DESCRIPTORS 6
#define CUSTOM_DESCRIPTOR_NUMBER 6
#define NOUR_DESCRIPTORS 7

typedef void (*device_connected_t)(uint16_t interface, uint16_t vid, uint16_t pid);
typedef void (*device_disconnected_t)(uint8_t dev_addr);
typedef void (*main_loop_task_t)();
typedef void (*handle_received_report_t)(const uint8_t* report, int len, uint16_t interface, uint8_t external_report_id);
typedef uint16_t (*handle_get_report_t)(uint8_t report_id, uint8_t* buffer, uint16_t reqlen);
typedef void (*handle_set_report_t)(uint8_t report_id, const uint8_t* buffer, uint16_t reqlen);
typedef bool (*set_report_synchronous_t)(uint8_t report_id);
typedef void (*handle_get_report_response_t)(uint16_t interface, uint8_t report_id, uint8_t* report, uint16_t len);
typedef void (*handle_set_report_complete_t)(uint16_t interface, uint8_t report_id);
typedef void (*clear_report_t)(uint8_t* report, uint8_t report_id, uint16_t len);
typedef int32_t (*default_value_t)(uint32_t usage);
typedef void (*sanitize_report_t)(uint8_t report_id, uint8_t* buffer, uint16_t len);
typedef bool (*should_cause_wakeup_t)(uint8_t report_id, const uint8_t* buffer, uint16_t len);

// Config.boot_protocol, the USB HID interface protocol: whether the interface is a boot
// keyboard or a boot mouse. If the host switches to the boot protocol, the reports are
// the ones in boot_kb_report_descriptor or boot_mouse_report_descriptor.
enum BootProtocol : uint8_t {
    BOOT_PROTOCOL_NONE = 0,
    BOOT_PROTOCOL_KEYBOARD = 1,
    BOOT_PROTOCOL_MOUSE = 2,
};

struct our_descriptor_def_t {
    uint8_t idx;
    const uint8_t* descriptor;
    uint32_t descriptor_length;
    // For the USB interface. The Bluetooth version always has an OUT endpoint.
    bool remote_wakeup = false;
    bool out_endpoint = false;
    uint16_t vid = 0;
    uint16_t pid = 0;
    device_connected_t device_connected = nullptr;
    device_disconnected_t device_disconnected = nullptr;
    main_loop_task_t main_loop_task = nullptr;
    handle_received_report_t handle_received_report = nullptr;
    handle_get_report_t handle_get_report = nullptr;
    handle_set_report_t handle_set_report = nullptr;
    set_report_synchronous_t set_report_synchronous = nullptr;
    handle_get_report_response_t handle_get_report_response = nullptr;
    handle_set_report_complete_t handle_set_report_complete = nullptr;
    clear_report_t clear_report = nullptr;
    default_value_t default_value = nullptr;
    sanitize_report_t sanitize_report = nullptr;
    should_cause_wakeup_t should_cause_wakeup = nullptr;
    // For unmapped passthrough with gamepad normalization on: pairs of
    // { normalized input usage, our usage }. Our usages listed here get their
    // input from the normalized usage; our usages not listed that appear as
    // a normalized usage get none (that input goes elsewhere); the rest pass
    // through 1:1. nullptr means everything passes through 1:1.
    const uint32_t (*passthrough_map)[2] = nullptr;
    uint16_t passthrough_map_length = 0;
};

extern const our_descriptor_def_t our_descriptors[];

const our_descriptor_def_t* get_our_descriptor(uint8_t number);
// False if the config now asks for a different descriptor than the one the
// host enumerated (it takes effect after a reboot), so reports shouldn't be sent.
bool our_descriptor_matches_config();

// Makes the custom descriptor in the config the one used for the custom
// device type. Call at boot. Returns false if it isn't valid.
bool activate_custom_descriptor();
// Call when the config changes.
void update_custom_descriptor_stale();

extern const uint8_t config_report_descriptor[];
extern const uint32_t config_report_descriptor_length;

extern const uint8_t boot_kb_report_descriptor[];
extern const uint32_t boot_kb_report_descriptor_length;
extern const uint8_t boot_mouse_report_descriptor[];
extern const uint32_t boot_mouse_report_descriptor_length;

#endif
