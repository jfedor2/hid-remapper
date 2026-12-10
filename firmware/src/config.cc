#include <cstdio>
#include <cstring>

#include "config.h"
#include "config_pb.h"
#include "crc.h"
#include "globals.h"
#include "interval_override.h"
#include "our_descriptor.h"
#include "platform.h"
#include "remapper.h"

#define LEGACY_NMACROS_8 8
#define LEGACY_NMACROS 32
#define LEGACY_NEXPRESSIONS 8

// Older configs have one for all macros.
static uint8_t legacy_macro_entry_duration = 0;

const uint8_t CONFIG_VERSION = 18;

const uint8_t CONFIG_FLAG_UNMAPPED_PASSTHROUGH = 0x01;
const uint8_t CONFIG_FLAG_UNMAPPED_PASSTHROUGH_MASK = 0b00001111;
const uint8_t CONFIG_FLAG_UNMAPPED_PASSTHROUGH_BIT = 0;
const uint8_t CONFIG_FLAG_IGNORE_AUTH_DEV_INPUTS_BIT = 4;
const uint8_t CONFIG_FLAG_GPIO_OUTPUT_MODE_BIT = 5;
const uint8_t CONFIG_FLAG_NORMALIZE_GAMEPAD_INPUTS_BIT = 6;

ConfigCommand last_config_command = ConfigCommand::NO_COMMAND;
static bool last_config_command_pb = false;

bool checksum_ok(const uint8_t* buffer, uint16_t data_size) {
    return crc32(buffer, data_size - 4) == ((crc32_t*) (buffer + data_size - 4))->crc32;
}

bool persisted_version_ok(const uint8_t* buffer) {
    uint8_t version = ((config_version_t*) buffer)->version;
    return (version >= 3) && (version <= CONFIG_VERSION);
}

static mapping_config_t mapping_config_10_to_11(mapping_config10_t mapping) {
    return (mapping_config_t){
        .target_usage = mapping.target_usage,
        .source_usage = mapping.source_usage,
        .scaling = mapping.scaling,
        .layer_mask = mapping.layer_mask,
        .flags = mapping.flags,
    };
}

// Older configs have a hub port number for the source and target.
static mapping_config_t mapping_from_legacy(const mapping_config11_t& mapping) {
    return (mapping_config_t){
        .target_usage = mapping.target_usage,
        .source_usage = mapping.source_usage,
        .scaling = mapping.scaling,
        .layer_mask = mapping.layer_mask,
        .flags = mapping.flags,
        .source_port = legacy_hub_port_path(mapping.hub_ports & 0x0F),
        .target_port = legacy_hub_port_path(mapping.hub_ports >> 4),
    };
}

// Older configs don't say what top-level collections usages are in. Our own made-up usages
// are in ours, and each of the built-in descriptors has a usage in one collection only, so
// a target's collection is clear. Keyboard LEDs (outputs to devices) go to any device's.
static uint8_t legacy_target_tlc(uint32_t usage) {
    if ((usage == 0) || is_remapper_usage(usage)) {
        return canonical_tlc(usage, 0);
    }
    uint16_t page = usage >> 16;
    if (page == 0x0008) {
        return 0;
    }
    switch (our_descriptor_number) {
        case 0:  // keyboard, mouse and consumer control
        case 1:  // the same with an absolute mouse
            if (page == 0x0007) {
                return intern_tlc(0x00010006);
            }
            if (((page == 0x000C) && (usage != 0x000C0238)) || (page == 0x000B)) {
                return intern_tlc(0x000C0001);
            }
            return intern_tlc(0x00010002);
        case 2:
        case 3:
        case 4:
        case 5:  // gamepads
            return intern_tlc(0x00010005);
        default:
            return 0;
    }
}

// Fills in the top-level collections.
static void add_legacy_tlcs() {
    for (auto& mapping : config_mappings) {
        mapping.source_tlc = canonical_tlc(mapping.source_usage, 0);
        mapping.target_tlc = legacy_target_tlc(mapping.target_usage);
    }
    my_mutex_enter(MutexId::MACROS);
    for (auto& macro : macros) {
        for (auto& entry : macro.entries) {
            for (auto& item : entry) {
                item.tlc = legacy_target_tlc(item.usage);
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);
    my_mutex_enter(MutexId::EXPRESSIONS);
    for (auto& expr : expressions) {
        for (auto& elem : expr) {
            if (op_pushes_usage(elem.op)) {
                elem.tlc = canonical_tlc(elem.val, 0);
            }
        }
    }
    my_mutex_exit(MutexId::EXPRESSIONS);
}

void load_config_v3_v4(const uint8_t* persisted_config) {
    persist_config_v4_t* config = (persist_config_v4_t*) persisted_config;
    if (config->version == 3) {
        unmapped_passthrough_layer_mask = (config->flags & CONFIG_FLAG_UNMAPPED_PASSTHROUGH) ? 1 : 0;
    }
    if (config->version >= 4) {
        unmapped_passthrough_layer_mask =
            (config->flags & CONFIG_FLAG_UNMAPPED_PASSTHROUGH_MASK) >> CONFIG_FLAG_UNMAPPED_PASSTHROUGH_BIT;
    }
    partial_scroll_timeout = config->partial_scroll_timeout;
    interval_override = config->interval_override;
    mapping_config10_t* buffer_mappings = (mapping_config10_t*) (persisted_config + sizeof(persist_config_v4_t));
    for (uint32_t i = 0; i < config->mapping_count; i++) {
        config_mappings.push_back(mapping_config_10_to_11(buffer_mappings[i]));
        if (config->version == 3) {
            config_mappings.back().layer_mask = 1 << config_mappings.back().layer_mask;
        }
    }

    if (config->version >= 4) {
        const uint8_t* macros_config_ptr = (persisted_config + sizeof(persist_config_v4_t) + config->mapping_count * sizeof(mapping_config10_t));
        my_mutex_enter(MutexId::MACROS);
        for (int i = 0; i < LEGACY_NMACROS_8; i++) {
            macros[i].entries.clear();
            uint8_t macro_len = *macros_config_ptr;
            macros_config_ptr++;
            macros[i].entries.reserve(macro_len);
            for (int j = 0; j < macro_len; j++) {
                uint8_t entry_len = *macros_config_ptr;
                macros_config_ptr++;
                macros[i].entries.push_back({});
                macros[i].entries.back().reserve(entry_len);
                for (int k = 0; k < entry_len; k++) {
                    macros[i].entries.back().push_back((macro_usage_t){ .usage = ((macro_item_t*) macros_config_ptr)->usage, .tlc = 0, .value = 1 });
                    macros_config_ptr += sizeof(macro_item_t);
                }
            }
        }
        my_mutex_exit(MutexId::MACROS);
    }
}

void load_config_v5(const uint8_t* persisted_config) {
    persist_config_v5_t* config = (persist_config_v5_t*) persisted_config;
    unmapped_passthrough_layer_mask =
        (config->flags & CONFIG_FLAG_UNMAPPED_PASSTHROUGH_MASK) >> CONFIG_FLAG_UNMAPPED_PASSTHROUGH_BIT;
    partial_scroll_timeout = config->partial_scroll_timeout;
    tap_hold_threshold = config->tap_hold_threshold;
    interval_override = config->interval_override;
    mapping_config10_t* buffer_mappings = (mapping_config10_t*) (persisted_config + sizeof(persist_config_v5_t));
    for (uint32_t i = 0; i < config->mapping_count; i++) {
        config_mappings.push_back(mapping_config_10_to_11(buffer_mappings[i]));
    }

    const uint8_t* macros_config_ptr = (persisted_config + sizeof(persist_config_v5_t) + config->mapping_count * sizeof(mapping_config10_t));
    my_mutex_enter(MutexId::MACROS);
    for (int i = 0; i < LEGACY_NMACROS_8; i++) {
        macros[i].entries.clear();
        uint8_t macro_len = *macros_config_ptr;
        macros_config_ptr++;
        macros[i].entries.reserve(macro_len);
        for (int j = 0; j < macro_len; j++) {
            uint8_t entry_len = *macros_config_ptr;
            macros_config_ptr++;
            macros[i].entries.push_back({});
            macros[i].entries.back().reserve(entry_len);
            for (int k = 0; k < entry_len; k++) {
                macros[i].entries.back().push_back((macro_usage_t){ .usage = ((macro_item_t*) macros_config_ptr)->usage, .tlc = 0, .value = 1 });
                macros_config_ptr += sizeof(macro_item_t);
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);
}

void load_config_v6(const uint8_t* persisted_config) {
    persist_config_v6_t* config = (persist_config_v6_t*) persisted_config;
    unmapped_passthrough_layer_mask =
        (config->flags & CONFIG_FLAG_UNMAPPED_PASSTHROUGH_MASK) >> CONFIG_FLAG_UNMAPPED_PASSTHROUGH_BIT;
    partial_scroll_timeout = config->partial_scroll_timeout;
    tap_hold_threshold = config->tap_hold_threshold;
    interval_override = config->interval_override;
    mapping_config10_t* buffer_mappings = (mapping_config10_t*) (persisted_config + sizeof(persist_config_v6_t));
    for (uint32_t i = 0; i < config->mapping_count; i++) {
        config_mappings.push_back(mapping_config_10_to_11(buffer_mappings[i]));
    }

    const uint8_t* macros_config_ptr = (persisted_config + sizeof(persist_config_v6_t) + config->mapping_count * sizeof(mapping_config10_t));
    my_mutex_enter(MutexId::MACROS);
    for (int i = 0; i < LEGACY_NMACROS_8; i++) {
        macros[i].entries.clear();
        uint8_t macro_len = *macros_config_ptr;
        macros_config_ptr++;
        macros[i].entries.reserve(macro_len);
        for (int j = 0; j < macro_len; j++) {
            uint8_t entry_len = *macros_config_ptr;
            macros_config_ptr++;
            macros[i].entries.push_back({});
            macros[i].entries.back().reserve(entry_len);
            for (int k = 0; k < entry_len; k++) {
                macros[i].entries.back().push_back((macro_usage_t){ .usage = ((macro_item_t*) macros_config_ptr)->usage, .tlc = 0, .value = 1 });
                macros_config_ptr += sizeof(macro_item_t);
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);

    const uint8_t* expr_config_ptr = macros_config_ptr;
    my_mutex_enter(MutexId::EXPRESSIONS);
    for (int i = 0; i < LEGACY_NEXPRESSIONS; i++) {
        expressions[i].clear();
        uint8_t expr_len = *expr_config_ptr;
        expr_config_ptr++;
        expressions[i].reserve(expr_len);
        for (int j = 0; j < expr_len; j++) {
            uint8_t op = *expr_config_ptr;
            expr_config_ptr++;
            uint32_t val = 0;
            if (op_has_operand((Op) op)) {
                val = ((expr_val_t*) expr_config_ptr)->val;
                expr_config_ptr += sizeof(expr_val_t);
            }
            expressions[i].push_back((expr_elem_t){ .op = (Op) op, .val = val });
        }
    }
    my_mutex_exit(MutexId::EXPRESSIONS);
}

void load_config_v7_v8(const uint8_t* persisted_config) {
    // v8 is same as v7, it just introduces some new expression ops

    persist_config_v7_t* config = (persist_config_v7_t*) persisted_config;
    unmapped_passthrough_layer_mask =
        (config->flags & CONFIG_FLAG_UNMAPPED_PASSTHROUGH_MASK) >> CONFIG_FLAG_UNMAPPED_PASSTHROUGH_BIT;
    partial_scroll_timeout = config->partial_scroll_timeout;
    tap_hold_threshold = config->tap_hold_threshold;
    gpio_debounce_time = config->gpio_debounce_time_ms * 1000;
    interval_override = config->interval_override;
    mapping_config10_t* buffer_mappings = (mapping_config10_t*) (persisted_config + sizeof(persist_config_v7_t));
    for (uint32_t i = 0; i < config->mapping_count; i++) {
        config_mappings.push_back(mapping_config_10_to_11(buffer_mappings[i]));
    }

    const uint8_t* macros_config_ptr = (persisted_config + sizeof(persist_config_v7_t) + config->mapping_count * sizeof(mapping_config10_t));
    my_mutex_enter(MutexId::MACROS);
    for (int i = 0; i < LEGACY_NMACROS; i++) {
        macros[i].entries.clear();
        uint8_t macro_len = *macros_config_ptr;
        macros_config_ptr++;
        macros[i].entries.reserve(macro_len);
        for (int j = 0; j < macro_len; j++) {
            uint8_t entry_len = *macros_config_ptr;
            macros_config_ptr++;
            macros[i].entries.push_back({});
            macros[i].entries.back().reserve(entry_len);
            for (int k = 0; k < entry_len; k++) {
                macros[i].entries.back().push_back((macro_usage_t){ .usage = ((macro_item_t*) macros_config_ptr)->usage, .tlc = 0, .value = 1 });
                macros_config_ptr += sizeof(macro_item_t);
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);

    const uint8_t* expr_config_ptr = macros_config_ptr;
    my_mutex_enter(MutexId::EXPRESSIONS);
    for (int i = 0; i < LEGACY_NEXPRESSIONS; i++) {
        expressions[i].clear();
        uint8_t expr_len = *expr_config_ptr;
        expr_config_ptr++;
        expressions[i].reserve(expr_len);
        for (int j = 0; j < expr_len; j++) {
            uint8_t op = *expr_config_ptr;
            expr_config_ptr++;
            uint32_t val = 0;
            if (op_has_operand((Op) op)) {
                val = ((expr_val_t*) expr_config_ptr)->val;
                expr_config_ptr += sizeof(expr_val_t);
            }
            expressions[i].push_back((expr_elem_t){ .op = (Op) op, .val = val });
        }
    }
    my_mutex_exit(MutexId::EXPRESSIONS);
}

void load_config_v9(const uint8_t* persisted_config) {
    persist_config_v9_t* config = (persist_config_v9_t*) persisted_config;
    unmapped_passthrough_layer_mask =
        (config->flags & CONFIG_FLAG_UNMAPPED_PASSTHROUGH_MASK) >> CONFIG_FLAG_UNMAPPED_PASSTHROUGH_BIT;
    ignore_auth_dev_inputs = config->flags & (1 << CONFIG_FLAG_IGNORE_AUTH_DEV_INPUTS_BIT);
    partial_scroll_timeout = config->partial_scroll_timeout;
    tap_hold_threshold = config->tap_hold_threshold;
    gpio_debounce_time = config->gpio_debounce_time_ms * 1000;
    interval_override = config->interval_override;
    our_descriptor_number = config->our_descriptor_number;
    if (our_descriptor_number >= NOUR_DESCRIPTORS) {
        our_descriptor_number = 0;
    }
    mapping_config10_t* buffer_mappings = (mapping_config10_t*) (persisted_config + sizeof(persist_config_v9_t));
    for (uint32_t i = 0; i < config->mapping_count; i++) {
        config_mappings.push_back(mapping_config_10_to_11(buffer_mappings[i]));
    }

    const uint8_t* macros_config_ptr = (persisted_config + sizeof(persist_config_v9_t) + config->mapping_count * sizeof(mapping_config10_t));
    my_mutex_enter(MutexId::MACROS);
    for (int i = 0; i < LEGACY_NMACROS; i++) {
        macros[i].entries.clear();
        uint8_t macro_len = *macros_config_ptr;
        macros_config_ptr++;
        macros[i].entries.reserve(macro_len);
        for (int j = 0; j < macro_len; j++) {
            uint8_t entry_len = *macros_config_ptr;
            macros_config_ptr++;
            macros[i].entries.push_back({});
            macros[i].entries.back().reserve(entry_len);
            for (int k = 0; k < entry_len; k++) {
                macros[i].entries.back().push_back((macro_usage_t){ .usage = ((macro_item_t*) macros_config_ptr)->usage, .tlc = 0, .value = 1 });
                macros_config_ptr += sizeof(macro_item_t);
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);

    const uint8_t* expr_config_ptr = macros_config_ptr;
    my_mutex_enter(MutexId::EXPRESSIONS);
    for (int i = 0; i < LEGACY_NEXPRESSIONS; i++) {
        expressions[i].clear();
        uint8_t expr_len = *expr_config_ptr;
        expr_config_ptr++;
        expressions[i].reserve(expr_len);
        for (int j = 0; j < expr_len; j++) {
            uint8_t op = *expr_config_ptr;
            expr_config_ptr++;
            uint32_t val = 0;
            if (op_has_operand((Op) op)) {
                val = ((expr_val_t*) expr_config_ptr)->val;
                expr_config_ptr += sizeof(expr_val_t);
            }
            expressions[i].push_back((expr_elem_t){ .op = (Op) op, .val = val });
        }
    }
    my_mutex_exit(MutexId::EXPRESSIONS);
}

void load_config_v10(const uint8_t* persisted_config) {
    persist_config_v10_t* config = (persist_config_v10_t*) persisted_config;
    unmapped_passthrough_layer_mask =
        (config->flags & CONFIG_FLAG_UNMAPPED_PASSTHROUGH_MASK) >> CONFIG_FLAG_UNMAPPED_PASSTHROUGH_BIT;
    ignore_auth_dev_inputs = config->flags & (1 << CONFIG_FLAG_IGNORE_AUTH_DEV_INPUTS_BIT);
    gpio_output_mode = !!(config->flags & (1 << CONFIG_FLAG_GPIO_OUTPUT_MODE_BIT));
    partial_scroll_timeout = config->partial_scroll_timeout;
    tap_hold_threshold = config->tap_hold_threshold;
    gpio_debounce_time = config->gpio_debounce_time_ms * 1000;
    interval_override = config->interval_override;
    our_descriptor_number = config->our_descriptor_number;
    if (our_descriptor_number >= NOUR_DESCRIPTORS) {
        our_descriptor_number = 0;
    }
    legacy_macro_entry_duration = config->macro_entry_duration;
    mapping_config10_t* buffer_mappings = (mapping_config10_t*) (persisted_config + sizeof(persist_config_v10_t));
    for (uint32_t i = 0; i < config->mapping_count; i++) {
        config_mappings.push_back(mapping_config_10_to_11(buffer_mappings[i]));
    }

    const uint8_t* macros_config_ptr = (persisted_config + sizeof(persist_config_v10_t) + config->mapping_count * sizeof(mapping_config10_t));
    my_mutex_enter(MutexId::MACROS);
    for (int i = 0; i < LEGACY_NMACROS; i++) {
        macros[i].entries.clear();
        uint8_t macro_len = *macros_config_ptr;
        macros_config_ptr++;
        macros[i].entries.reserve(macro_len);
        for (int j = 0; j < macro_len; j++) {
            uint8_t entry_len = *macros_config_ptr;
            macros_config_ptr++;
            macros[i].entries.push_back({});
            macros[i].entries.back().reserve(entry_len);
            for (int k = 0; k < entry_len; k++) {
                macros[i].entries.back().push_back((macro_usage_t){ .usage = ((macro_item_t*) macros_config_ptr)->usage, .tlc = 0, .value = 1 });
                macros_config_ptr += sizeof(macro_item_t);
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);

    const uint8_t* expr_config_ptr = macros_config_ptr;
    my_mutex_enter(MutexId::EXPRESSIONS);
    for (int i = 0; i < LEGACY_NEXPRESSIONS; i++) {
        expressions[i].clear();
        uint8_t expr_len = *expr_config_ptr;
        expr_config_ptr++;
        expressions[i].reserve(expr_len);
        for (int j = 0; j < expr_len; j++) {
            uint8_t op = *expr_config_ptr;
            expr_config_ptr++;
            uint32_t val = 0;
            if (op_has_operand((Op) op)) {
                val = ((expr_val_t*) expr_config_ptr)->val;
                expr_config_ptr += sizeof(expr_val_t);
            }
            expressions[i].push_back((expr_elem_t){ .op = (Op) op, .val = val });
        }
    }
    my_mutex_exit(MutexId::EXPRESSIONS);
}

void load_config_v11(const uint8_t* persisted_config) {
    persist_config_v11_t* config = (persist_config_v11_t*) persisted_config;
    unmapped_passthrough_layer_mask =
        (config->flags & CONFIG_FLAG_UNMAPPED_PASSTHROUGH_MASK) >> CONFIG_FLAG_UNMAPPED_PASSTHROUGH_BIT;
    ignore_auth_dev_inputs = config->flags & (1 << CONFIG_FLAG_IGNORE_AUTH_DEV_INPUTS_BIT);
    gpio_output_mode = !!(config->flags & (1 << CONFIG_FLAG_GPIO_OUTPUT_MODE_BIT));
    partial_scroll_timeout = config->partial_scroll_timeout;
    tap_hold_threshold = config->tap_hold_threshold;
    gpio_debounce_time = config->gpio_debounce_time_ms * 1000;
    interval_override = config->interval_override;
    our_descriptor_number = config->our_descriptor_number;
    if (our_descriptor_number >= NOUR_DESCRIPTORS) {
        our_descriptor_number = 0;
    }
    legacy_macro_entry_duration = config->macro_entry_duration;
    mapping_config11_t* buffer_mappings = (mapping_config11_t*) (persisted_config + sizeof(persist_config_v11_t));
    for (uint32_t i = 0; i < config->mapping_count; i++) {
        config_mappings.push_back(mapping_from_legacy(buffer_mappings[i]));
    }

    const uint8_t* macros_config_ptr = (persisted_config + sizeof(persist_config_v11_t) + config->mapping_count * sizeof(mapping_config11_t));
    my_mutex_enter(MutexId::MACROS);
    for (int i = 0; i < LEGACY_NMACROS; i++) {
        macros[i].entries.clear();
        uint8_t macro_len = *macros_config_ptr;
        macros_config_ptr++;
        macros[i].entries.reserve(macro_len);
        for (int j = 0; j < macro_len; j++) {
            uint8_t entry_len = *macros_config_ptr;
            macros_config_ptr++;
            macros[i].entries.push_back({});
            macros[i].entries.back().reserve(entry_len);
            for (int k = 0; k < entry_len; k++) {
                macros[i].entries.back().push_back((macro_usage_t){ .usage = ((macro_item_t*) macros_config_ptr)->usage, .tlc = 0, .value = 1 });
                macros_config_ptr += sizeof(macro_item_t);
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);

    const uint8_t* expr_config_ptr = macros_config_ptr;
    my_mutex_enter(MutexId::EXPRESSIONS);
    for (int i = 0; i < LEGACY_NEXPRESSIONS; i++) {
        expressions[i].clear();
        uint8_t expr_len = *expr_config_ptr;
        expr_config_ptr++;
        expressions[i].reserve(expr_len);
        for (int j = 0; j < expr_len; j++) {
            uint8_t op = *expr_config_ptr;
            expr_config_ptr++;
            uint32_t val = 0;
            if (op_has_operand((Op) op)) {
                val = ((expr_val_t*) expr_config_ptr)->val;
                expr_config_ptr += sizeof(expr_val_t);
            }
            expressions[i].push_back((expr_elem_t){ .op = (Op) op, .val = val });
        }
    }
    my_mutex_exit(MutexId::EXPRESSIONS);
}

void load_config_v12(const uint8_t* persisted_config) {
    persist_config_v12_t* config = (persist_config_v12_t*) persisted_config;
    unmapped_passthrough_layer_mask = config->unmapped_passthrough_layer_mask;
    ignore_auth_dev_inputs = config->flags & (1 << CONFIG_FLAG_IGNORE_AUTH_DEV_INPUTS_BIT);
    gpio_output_mode = !!(config->flags & (1 << CONFIG_FLAG_GPIO_OUTPUT_MODE_BIT));
    partial_scroll_timeout = config->partial_scroll_timeout;
    tap_hold_threshold = config->tap_hold_threshold;
    gpio_debounce_time = config->gpio_debounce_time_ms * 1000;
    interval_override = config->interval_override;
    our_descriptor_number = config->our_descriptor_number;
    if (our_descriptor_number >= NOUR_DESCRIPTORS) {
        our_descriptor_number = 0;
    }
    legacy_macro_entry_duration = config->macro_entry_duration;
    mapping_config11_t* buffer_mappings = (mapping_config11_t*) (persisted_config + sizeof(persist_config_v12_t));
    for (uint32_t i = 0; i < config->mapping_count; i++) {
        config_mappings.push_back(mapping_from_legacy(buffer_mappings[i]));
    }

    const uint8_t* macros_config_ptr = (persisted_config + sizeof(persist_config_v12_t) + config->mapping_count * sizeof(mapping_config11_t));
    my_mutex_enter(MutexId::MACROS);
    for (int i = 0; i < LEGACY_NMACROS; i++) {
        macros[i].entries.clear();
        uint8_t macro_len = *macros_config_ptr;
        macros_config_ptr++;
        macros[i].entries.reserve(macro_len);
        for (int j = 0; j < macro_len; j++) {
            uint8_t entry_len = *macros_config_ptr;
            macros_config_ptr++;
            macros[i].entries.push_back({});
            macros[i].entries.back().reserve(entry_len);
            for (int k = 0; k < entry_len; k++) {
                macros[i].entries.back().push_back((macro_usage_t){ .usage = ((macro_item_t*) macros_config_ptr)->usage, .tlc = 0, .value = 1 });
                macros_config_ptr += sizeof(macro_item_t);
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);

    const uint8_t* expr_config_ptr = macros_config_ptr;
    my_mutex_enter(MutexId::EXPRESSIONS);
    for (int i = 0; i < LEGACY_NEXPRESSIONS; i++) {
        expressions[i].clear();
        uint8_t expr_len = *expr_config_ptr;
        expr_config_ptr++;
        expressions[i].reserve(expr_len);
        for (int j = 0; j < expr_len; j++) {
            uint8_t op = *expr_config_ptr;
            expr_config_ptr++;
            uint32_t val = 0;
            if (op_has_operand((Op) op)) {
                val = ((expr_val_t*) expr_config_ptr)->val;
                expr_config_ptr += sizeof(expr_val_t);
            }
            expressions[i].push_back((expr_elem_t){ .op = (Op) op, .val = val });
        }
    }
    my_mutex_exit(MutexId::EXPRESSIONS);

    my_mutex_enter(MutexId::QUIRKS);
    quirk_t* quirk_config_ptr = (quirk_t*) expr_config_ptr;
    for (int i = 0; i < config->quirk_count; i++) {
        quirks.push_back(tlc_quirk_t{ *quirk_config_ptr });
        quirk_config_ptr++;
    }
    my_mutex_exit(MutexId::QUIRKS);
}

void load_config_v13(const uint8_t* persisted_config) {
    persist_config_v13_t* config = (persist_config_v13_t*) persisted_config;
    unmapped_passthrough_layer_mask = config->unmapped_passthrough_layer_mask;
    ignore_auth_dev_inputs = config->flags & (1 << CONFIG_FLAG_IGNORE_AUTH_DEV_INPUTS_BIT);
    gpio_output_mode = !!(config->flags & (1 << CONFIG_FLAG_GPIO_OUTPUT_MODE_BIT));
    partial_scroll_timeout = config->partial_scroll_timeout;
    tap_hold_threshold = config->tap_hold_threshold;
    gpio_debounce_time = config->gpio_debounce_time_ms * 1000;
    interval_override = config->interval_override;
    our_descriptor_number = config->our_descriptor_number;
    if (our_descriptor_number >= NOUR_DESCRIPTORS) {
        our_descriptor_number = 0;
    }
    legacy_macro_entry_duration = config->macro_entry_duration;
    mapping_config11_t* buffer_mappings = (mapping_config11_t*) (persisted_config + sizeof(persist_config_v13_t));
    for (uint32_t i = 0; i < config->mapping_count; i++) {
        config_mappings.push_back(mapping_from_legacy(buffer_mappings[i]));
    }

    const uint8_t* macros_config_ptr = (persisted_config + sizeof(persist_config_v13_t) + config->mapping_count * sizeof(mapping_config11_t));
    my_mutex_enter(MutexId::MACROS);
    for (int i = 0; i < LEGACY_NMACROS; i++) {
        macros[i].entries.clear();
        uint8_t macro_len = *macros_config_ptr;
        macros_config_ptr++;
        macros[i].entries.reserve(macro_len);
        for (int j = 0; j < macro_len; j++) {
            uint8_t entry_len = *macros_config_ptr;
            macros_config_ptr++;
            macros[i].entries.push_back({});
            macros[i].entries.back().reserve(entry_len);
            for (int k = 0; k < entry_len; k++) {
                macros[i].entries.back().push_back((macro_usage_t){ .usage = ((macro_item_t*) macros_config_ptr)->usage, .tlc = 0, .value = 1 });
                macros_config_ptr += sizeof(macro_item_t);
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);

    const uint8_t* expr_config_ptr = macros_config_ptr;
    my_mutex_enter(MutexId::EXPRESSIONS);
    for (int i = 0; i < LEGACY_NEXPRESSIONS; i++) {
        expressions[i].clear();
        uint16_t expr_len = ((uint16_val_t*) expr_config_ptr)->val;
        expr_config_ptr += 2;
        expressions[i].reserve(expr_len);
        for (int j = 0; j < expr_len; j++) {
            uint8_t op = *expr_config_ptr;
            expr_config_ptr++;
            uint32_t val = 0;
            if (op_has_operand((Op) op)) {
                val = ((expr_val_t*) expr_config_ptr)->val;
                expr_config_ptr += sizeof(expr_val_t);
            }
            expressions[i].push_back((expr_elem_t){ .op = (Op) op, .val = val });
        }
    }
    my_mutex_exit(MutexId::EXPRESSIONS);

    my_mutex_enter(MutexId::QUIRKS);
    quirk_t* quirk_config_ptr = (quirk_t*) expr_config_ptr;
    for (int i = 0; i < config->quirk_count; i++) {
        quirks.push_back(tlc_quirk_t{ *quirk_config_ptr });
        quirk_config_ptr++;
    }
    my_mutex_exit(MutexId::QUIRKS);
}

// Older configs always have this many of them.
static void allocate_legacy() {
    my_mutex_enter(MutexId::MACROS);
    if (macros.size() < LEGACY_NMACROS) {
        macros.resize(LEGACY_NMACROS);
    }
    my_mutex_exit(MutexId::MACROS);
    my_mutex_enter(MutexId::EXPRESSIONS);
    if (expressions.size() < LEGACY_NEXPRESSIONS) {
        expressions.resize(LEGACY_NEXPRESSIONS);
    }
    my_mutex_exit(MutexId::EXPRESSIONS);
}

// Drops the empty ones at the end.
template <typename T>
static void drop_empty(std::vector<T>& list) {
    while (!list.empty() && list.back().empty()) {
        list.pop_back();
    }
    list.shrink_to_fit();
}

static bool load_legacy_config(const uint8_t* persisted_config) {
    if (!checksum_ok(persisted_config, PERSISTED_CONFIG_SIZE) || !persisted_version_ok(persisted_config)) {
        return false;
    }

    uint8_t version = ((config_version_t*) persisted_config)->version;

    if (version < 18) {
        // Normalize gamepad inputs defaults to true, but if we're loading a <18 config,
        // set it to false to preserve previous behavior.
        normalize_gamepad_inputs = false;
    }

    if ((version == 3) || (version == 4)) {
        load_config_v3_v4(persisted_config);
        return true;
    }

    if (version == 5) {
        load_config_v5(persisted_config);
        return true;
    }

    if (version == 6) {
        load_config_v6(persisted_config);
        return true;
    }

    if ((version == 7) || (version == 8)) {
        load_config_v7_v8(persisted_config);
        return true;
    }

    if (version == 9) {
        load_config_v9(persisted_config);
        return true;
    }

    if (version == 10) {
        load_config_v10(persisted_config);
        return true;
    }

    if (version == 11) {
        load_config_v11(persisted_config);
        return true;
    }

    if (version == 12) {
        load_config_v12(persisted_config);
        return true;
    }

    // v14 is same as v13, it just introduces a new emulated device type
    // v15 is same as v14, it just introduces some new expression ops
    // v16 is same as v15, it just introduces a new expression op
    // v17 is same as v16, it introduces new expression ops and GET_FEATURE retry behavior

    if ((version == 13) ||
        (version == 14) ||
        (version == 15) ||
        (version == 16) ||
        (version == 17)) {
        load_config_v13(persisted_config);
        return true;
    }

    persist_config_v18_t* config = (persist_config_v18_t*) persisted_config;
    unmapped_passthrough_layer_mask = config->unmapped_passthrough_layer_mask;
    ignore_auth_dev_inputs = config->flags & (1 << CONFIG_FLAG_IGNORE_AUTH_DEV_INPUTS_BIT);
    gpio_output_mode = !!(config->flags & (1 << CONFIG_FLAG_GPIO_OUTPUT_MODE_BIT));
    normalize_gamepad_inputs = !!(config->flags & (1 << CONFIG_FLAG_NORMALIZE_GAMEPAD_INPUTS_BIT));
    partial_scroll_timeout = config->partial_scroll_timeout;
    tap_hold_threshold = config->tap_hold_threshold;
    gpio_debounce_time = config->gpio_debounce_time_ms * 1000;
    interval_override = config->interval_override;
    our_descriptor_number = config->our_descriptor_number;
    if (our_descriptor_number >= NOUR_DESCRIPTORS) {
        our_descriptor_number = 0;
    }
    legacy_macro_entry_duration = config->macro_entry_duration;
    mapping_config11_t* buffer_mappings = (mapping_config11_t*) (persisted_config + sizeof(persist_config_v18_t));
    for (uint32_t i = 0; i < config->mapping_count; i++) {
        config_mappings.push_back(mapping_from_legacy(buffer_mappings[i]));
    }

    const uint8_t* macros_config_ptr = (persisted_config + sizeof(persist_config_v18_t) + config->mapping_count * sizeof(mapping_config11_t));
    my_mutex_enter(MutexId::MACROS);
    for (int i = 0; i < LEGACY_NMACROS; i++) {
        macros[i].entries.clear();
        uint8_t macro_len = *macros_config_ptr;
        macros_config_ptr++;
        macros[i].entries.reserve(macro_len);
        for (int j = 0; j < macro_len; j++) {
            uint8_t entry_len = *macros_config_ptr;
            macros_config_ptr++;
            macros[i].entries.push_back({});
            macros[i].entries.back().reserve(entry_len);
            for (int k = 0; k < entry_len; k++) {
                macros[i].entries.back().push_back((macro_usage_t){ .usage = ((macro_item_t*) macros_config_ptr)->usage, .tlc = 0, .value = 1 });
                macros_config_ptr += sizeof(macro_item_t);
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);

    const uint8_t* expr_config_ptr = macros_config_ptr;
    my_mutex_enter(MutexId::EXPRESSIONS);
    for (int i = 0; i < LEGACY_NEXPRESSIONS; i++) {
        expressions[i].clear();
        uint16_t expr_len = ((uint16_val_t*) expr_config_ptr)->val;
        expr_config_ptr += 2;
        expressions[i].reserve(expr_len);
        for (int j = 0; j < expr_len; j++) {
            uint8_t op = *expr_config_ptr;
            expr_config_ptr++;
            uint32_t val = 0;
            if (op_has_operand((Op) op)) {
                val = ((expr_val_t*) expr_config_ptr)->val;
                expr_config_ptr += sizeof(expr_val_t);
            }
            expressions[i].push_back((expr_elem_t){ .op = (Op) op, .val = val });
        }
    }
    my_mutex_exit(MutexId::EXPRESSIONS);

    my_mutex_enter(MutexId::QUIRKS);
    quirk_t* quirk_config_ptr = (quirk_t*) expr_config_ptr;
    for (int i = 0; i < config->quirk_count; i++) {
        quirks.push_back(tlc_quirk_t{ *quirk_config_ptr });
        quirk_config_ptr++;
    }
    my_mutex_exit(MutexId::QUIRKS);

    return true;
}

bool load_config(const uint8_t* persisted_config) {
    allocate_legacy();
    bool loaded = load_legacy_config(persisted_config);
    my_mutex_enter(MutexId::MACROS);
    drop_empty(macros);
    for (auto& macro : macros) {
        macro.entry_duration = legacy_macro_entry_duration;
    }
    my_mutex_exit(MutexId::MACROS);
    my_mutex_enter(MutexId::EXPRESSIONS);
    drop_empty(expressions);
    my_mutex_exit(MutexId::EXPRESSIONS);
    if (!loaded) {
        return false;
    }
    add_legacy_tlcs();
    return true;
}

void reset_resolution_multiplier() {
    // reset hi-res scroll on reboots
    resolution_multiplier = 0;
}

uint16_t handle_get_report1(uint8_t report_id, uint8_t* buffer, uint16_t reqlen) {
    if (report_id != REPORT_ID_CONFIG) {
        return 0;
    }
    if (last_config_command_pb) {
        uint16_t len = config_pb_fill_response(last_config_command, buffer, reqlen);
        // No response yet (see config_pb_mapping_processed()): the host asks again.
        if (len != 0) {
            last_config_command = ConfigCommand::NO_COMMAND;
        }
        return len;
    }
    // Legacy config tools: only GET_CONFIG is answered, with a version none
    // of them knows, so they tell the user the firmware is newer than they
    // support.
    if ((reqlen < CONFIG_SIZE) ||
        ((last_config_command != ConfigCommand::GET_CONFIG) && (last_config_command != ConfigCommand::INVALID_COMMAND))) {
        return 0;
    }
    get_feature_t* config_buffer = (get_feature_t*) buffer;
    memset(config_buffer, 0, sizeof(get_feature_t));
    if (last_config_command == ConfigCommand::GET_CONFIG) {
        config_buffer->data[0] = CONFIG_PB_FRAMING_VERSION;
    } else {
        memset(config_buffer, 0xFF, sizeof(get_feature_t));
    }
    config_buffer->crc32 = crc32((uint8_t*) config_buffer, CONFIG_SIZE - 4);
    last_config_command = ConfigCommand::NO_COMMAND;
    // Pad to the size of the report.
    uint16_t len = (reqlen < CONFIG_REPORT_SIZE) ? reqlen : CONFIG_REPORT_SIZE;
    memset(buffer + CONFIG_SIZE, 0, len - CONFIG_SIZE);
    return len;
}

// The commands that don't change the config (see config_pb_is_action_command()).
static void handle_action_command(ConfigCommand command, const uint8_t* data) {
    switch (command) {
        case ConfigCommand::RESET_INTO_BOOTSEL:
            reset_to_bootloader();
            break;
        case ConfigCommand::SUSPEND:
            suspended = true;
            break;
        case ConfigCommand::RESUME:
            resume_pending = true;
            config_updated = true;
            reset_state();
            break;
        case ConfigCommand::PAIR_NEW_DEVICE:
            pair_new_device();
            break;
        case ConfigCommand::CLEAR_BONDS:
            clear_bonds();
            break;
        case ConfigCommand::SET_MONITOR_ENABLED: {
            monitor_t* monitor = (monitor_t*) data;
            set_monitor_enabled(monitor->enabled);
            break;
        }
        default:
            last_config_command = ConfigCommand::INVALID_COMMAND;
            break;
    }
}

void handle_set_report1(uint8_t report_id, uint8_t const* buffer, uint16_t bufsize) {
    if ((report_id == REPORT_ID_CONFIG) && (bufsize >= CONFIG_REPORT_SIZE) && (buffer[0] == CONFIG_PB_FRAMING_VERSION)) {
        last_config_command_pb = true;
        if (!checksum_ok(buffer, CONFIG_REPORT_SIZE)) {
            last_config_command = ConfigCommand::INVALID_COMMAND;
            return;
        }
        ConfigCommand command = (ConfigCommand) buffer[1];
        last_config_command = command;
        if (config_pb_handle_command(command, buffer + 2)) {
            return;
        }
        if (config_pb_is_action_command(command)) {
            handle_action_command(command, buffer + 2);
        } else {
            last_config_command = ConfigCommand::INVALID_COMMAND;
        }
        return;
    }
    last_config_command_pb = false;
    if ((report_id == REPORT_ID_CONFIG) && (bufsize >= CONFIG_SIZE)) {
        if (checksum_ok(buffer, CONFIG_SIZE) && (buffer[1] == (uint8_t) ConfigCommand::GET_CONFIG)) {
            last_config_command = ConfigCommand::GET_CONFIG;
        } else {
            last_config_command = ConfigCommand::INVALID_COMMAND;
        }
    }
}
