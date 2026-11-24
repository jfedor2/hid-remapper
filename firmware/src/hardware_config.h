#ifndef _HARDWARE_CONFIG_H_
#define _HARDWARE_CONFIG_H_

#include <stdint.h>

#include "config.pb.h"
#include "config_storage.h"

// Pin overrides (HardwareConfig in proto/config.proto), so that a generic
// build can be used on a board we don't have a build for. Only the single
// variant supports them. Overrides take effect at boot.

#define HW_MAX_USB_PORTS 4

struct hw_pins_t {
    uint8_t usb_port_count;
    int8_t usb_dp_pins[HW_MAX_USB_PORTS];  // D- is D+ + 1
    int8_t vbus_enable_pin;                // -1 = none
    bool vbus_enable_active_high;
    int8_t activity_led_pin;  // -1 = none
    bool activity_led_inverted;
};

// The build's own pins, and the ones in use (defaults plus stored overrides).
extern const hw_pins_t hw_defaults;
extern hw_pins_t hw_effective;

// Reads the stored overrides. Call first thing at boot, before anything
// uses the pins.
void hardware_config_init();

// After board_init(), which sets up the build's default LED and VBUS enable
// pins: move them to the overridden pins.
void hardware_config_apply_board();

// Adds the PIO-USB host ports after the first one (after tusb_init()).
void hardware_config_add_host_ports();

// Checks an encoded HardwareConfig before it's stored.
bool hardware_config_valid(const uint8_t* data, uint32_t len);

SlotPair& hardware_slots();

uint8_t hardware_config_max_usb_ports();

void hardware_config_to_message(const hw_pins_t& pins, hid_remapper_HardwareConfig* m);

#endif
