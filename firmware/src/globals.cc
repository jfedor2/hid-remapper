#include "globals.h"

std::unordered_map<uint16_t, std::unordered_map<uint8_t, std::unordered_map<uint32_t, usage_def_t>>> their_usages;
std::unordered_map<uint16_t, std::unordered_map<uint8_t, std::unordered_map<uint32_t, usage_def_t>>> their_out_usages;
std::unordered_map<uint16_t, std::unordered_map<uint8_t, std::unordered_map<uint32_t, usage_def_t>>> their_feature_usages;

std::unordered_map<uint16_t, bool> has_report_id_theirs;

std::unordered_map<uint32_t, uint8_t*> out_reports;
std::unordered_map<uint32_t, uint8_t*> prev_out_reports;
std::unordered_map<uint32_t, uint8_t> out_report_sizes;
std::unordered_map<uint32_t, std::vector<uint32_t>> their_out_usages_flat;

std::unordered_map<uint16_t, uint8_t> interface_index;
uint32_t interface_index_in_use = 0;

std::vector<usage_rle_t> our_usages_rle;
std::vector<usage_rle_t> their_usages_rle;

volatile bool their_descriptor_updated = false;
volatile bool suspended = false;
volatile bool resume_pending = false;
volatile bool config_updated = false;

uint8_t unmapped_passthrough_layer_mask = 0b11111111;
uint32_t partial_scroll_timeout = 1000000;
uint32_t tap_hold_threshold = 200000;
uint64_t gpio_debounce_time = 5000;
uint8_t our_descriptor_number = 0;
uint8_t boot_protocol = BOOT_PROTOCOL_KEYBOARD;
bool ignore_auth_dev_inputs = false;
uint8_t gpio_output_mode = 0;
bool normalize_gamepad_inputs = true;
bool lock_configuration = false;
bool config_interface_enabled = true;

std::vector<mapping_config_t> config_mappings;

uint8_t resolution_multiplier = 0;

std::vector<macro_t> macros;

std::vector<std::vector<expr_elem_t>> expressions;

bool monitor_enabled = false;

const our_descriptor_def_t* our_descriptor;
uint8_t our_boot_protocol = BOOT_PROTOCOL_NONE;

uint8_t gpio_out_state[4] = { 0 };
uint16_t digipot_state[NDIGIPOTS] = { 0 };

std::vector<tlc_quirk_t> quirks;

std::vector<uint8_t> custom_descriptor;
uint16_t custom_vendor_id = 0;
uint16_t custom_product_id = 0;

bool boot_protocol_active = false;
bool boot_protocol_updated = false;

static uint32_t tlc_usages[MAX_TLCS] = { 0, REMAPPER_TLC_USAGE };  // [0] is "unknown"
static uint8_t tlc_count = 2;

uint8_t intern_tlc(uint32_t tlc_usage) {
    if (tlc_usage == 0) {
        return 0;
    }
    for (uint8_t i = 1; i < tlc_count; i++) {
        if (tlc_usages[i] == tlc_usage) {
            return i;
        }
    }
    if (tlc_count == MAX_TLCS) {
        return 0;
    }
    tlc_usages[tlc_count] = tlc_usage;
    return tlc_count++;
}

uint32_t tlc_usage(uint8_t tlc) {
    return (tlc < MAX_TLCS) ? tlc_usages[tlc] : 0;
}
