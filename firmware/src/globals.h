#ifndef _GLOBALS_H_
#define _GLOBALS_H_

#include "config_store.h"
#include "fixed_containers.h"
#include "our_descriptor.h"
#include "types.h"

// The usage lists the config tool gets in DeviceInfo. That message only has room for
// this many ranges in both lists together (see DEVICE_INFO_MAX_SIZE), so the rest
// aren't kept.
#define USAGE_RLE_MAX 185
typedef fixed_stack<usage_rle_t, USAGE_RLE_MAX> usage_rle_list_t;
extern usage_rle_list_t our_usages_rle;
extern usage_rle_list_t their_usages_rle;

extern volatile bool their_descriptor_updated;
extern volatile bool suspended;
extern volatile bool resume_pending;
extern volatile bool config_updated;

extern uint8_t unmapped_passthrough_layer_mask;
extern uint32_t partial_scroll_timeout;
extern uint32_t tap_hold_threshold;
extern uint64_t gpio_debounce_time;
extern uint8_t our_descriptor_number;
extern uint8_t boot_protocol;  // the setting, BootProtocol
extern bool ignore_auth_dev_inputs;
extern uint8_t gpio_output_mode;
extern bool normalize_gamepad_inputs;
extern bool force_high_resolution_scroll;
extern bool lock_configuration;  // the setting
extern bool config_interface_enabled;  // decided at boot


extern uint8_t resolution_multiplier;
extern bool resolution_multiplier_from_host;  // the host has set it since the last USB reset

#define NLAYERS 4


extern bool monitor_enabled;

extern const our_descriptor_def_t* our_descriptor;
extern uint8_t our_boot_protocol;  // the one in use, decided at boot

extern uint8_t gpio_out_state[4];

#ifndef NDIGIPOTS
#define NDIGIPOTS 6
#endif
extern uint16_t digipot_state[NDIGIPOTS];


// The user-defined descriptor (our_descriptor_number == CUSTOM_DESCRIPTOR_NUMBER).
extern uint16_t custom_vendor_id;  // 0 = default
extern uint16_t custom_product_id;

extern bool boot_protocol_active;  // the host switched to the boot protocol
extern bool boot_protocol_updated;

#endif
