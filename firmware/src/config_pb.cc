#include "config_pb.h"

#include <algorithm>
#include <cstdio>
#include <new>
#include <utility>
#include <vector>

#include <pb_decode.h>
#include <pb_encode.h>

#include "config.h"
#include "config.pb.h"
#include "crc.h"
#include "descriptor_parser.h"
#include "globals.h"
#include "interval_override.h"
#include "our_descriptor.h"
#include "platform.h"
#include "remapper.h"

#define CONFIG_SLOT_SIZE (16 * 1024)
#ifdef __ZEPHYR__
// The board overlays have a partition for the two slots.
#include <zephyr/devicetree.h>
#define CONFIG_SLOT_A_OFFSET DT_REG_ADDR(DT_NODELABEL(remapper_config_partition))
#define CONFIG_SLOT_B_OFFSET (CONFIG_SLOT_A_OFFSET + CONFIG_SLOT_SIZE)
static_assert(DT_REG_SIZE(DT_NODELABEL(remapper_config_partition)) == 2 * CONFIG_SLOT_SIZE);
#else
#define CONFIG_SLOT_A_OFFSET (960 * 1024)
#define CONFIG_SLOT_B_OFFSET (976 * 1024)
#endif
#define CONFIG_SLOT_MAGIC 0x31435248  // 'HRC1'

static SlotPair slots(CONFIG_SLOT_A_OFFSET, CONFIG_SLOT_B_OFFSET, CONFIG_SLOT_SIZE, CONFIG_SLOT_MAGIC);

SlotPair& config_slots() {
    return slots;
}

static const uint8_t MAPPING_FLAG_STICKY = 1 << 0;
static const uint8_t MAPPING_FLAG_TAP = 1 << 1;
static const uint8_t MAPPING_FLAG_HOLD = 1 << 2;

static const uint32_t DEFAULT_SCALING = 1000;
static const uint8_t MAX_OP = (uint8_t) Op::MACROQ;

// Everything a Config message sets, decoded and validated before any of it
// replaces the current config. Starts out with the defaults.
struct staged_config_t {
    std::vector<mapping_config_t> mappings;
    std::vector<macro_t> macros;
    std::vector<std::vector<expr_elem_t>> expressions;
    std::vector<tlc_quirk_t> quirks;

    uint8_t unmapped_passthrough_layer_mask = 0b11111111;
    uint32_t partial_scroll_timeout = 1000000;
    uint32_t tap_hold_threshold = 200000;
    uint64_t gpio_debounce_time = 5000;
    uint8_t interval_override = 0;
    uint8_t our_descriptor_number = 0;
    uint8_t boot_protocol = BOOT_PROTOCOL_KEYBOARD;
    bool ignore_auth_dev_inputs = false;
    uint8_t gpio_output_mode = 0;
    bool normalize_gamepad_inputs = true;
    bool lock_configuration = false;
    std::vector<uint8_t> custom_descriptor;
    uint16_t custom_vendor_id = 0;
    uint16_t custom_product_id = 0;
};

// Decoding

static bool decode_fixed32_list(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* list = (std::vector<uint32_t>*) *arg;
    while (stream->bytes_left) {
        uint32_t value;
        if (!pb_decode_fixed32(stream, &value)) {
            return false;
        }
        list->push_back(value);
    }
    return true;
}

static bool decode_varint_list(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* list = (std::vector<uint32_t>*) *arg;
    while (stream->bytes_left) {
        uint32_t value;
        if (!pb_decode_varint32(stream, &value)) {
            return false;
        }
        list->push_back(value);
    }
    return true;
}

static bool decode_mapping(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* staged = (staged_config_t*) *arg;
    hid_remapper_Mapping m = hid_remapper_Mapping_init_zero;
    if (!pb_decode(stream, hid_remapper_Mapping_fields, &m)) {
        return false;
    }
    if ((m.layer_mask > 0xFF) || (m.source_port > 0xFFFF) || (m.target_port > 0xFFFF)) {
        return false;
    }
    staged->mappings.push_back((mapping_config_t){
        .target_usage = m.target_usage,
        .source_usage = m.source_usage,
        .scaling = m.has_scaling ? m.scaling : (int32_t) DEFAULT_SCALING,
        .layer_mask = (uint8_t) m.layer_mask,
        .flags = (uint8_t) ((m.sticky ? MAPPING_FLAG_STICKY : 0) |
                            (m.tap ? MAPPING_FLAG_TAP : 0) |
                            (m.hold ? MAPPING_FLAG_HOLD : 0)),
        .source_port = (uint16_t) m.source_port,
        .target_port = (uint16_t) m.target_port,
        .source_tlc = canonical_tlc(m.source_usage, m.has_source_collection ? intern_tlc(m.source_collection) : (uint8_t) 0),
        .target_tlc = canonical_tlc(m.target_usage, m.has_target_collection ? intern_tlc(m.target_collection) : (uint8_t) 0),
    });
    return true;
}

static bool decode_sint32_list(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* list = (std::vector<int32_t>*) *arg;
    while (stream->bytes_left) {
        int64_t value;
        if (!pb_decode_svarint(stream, &value) || (value < INT32_MIN) || (value > INT32_MAX)) {
            return false;
        }
        list->push_back(value);
    }
    return true;
}

static bool decode_macro_entry(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* entries = (std::vector<std::vector<macro_usage_t>>*) *arg;
    std::vector<uint32_t> usages;
    std::vector<uint32_t> collections;
    std::vector<int32_t> values;
    hid_remapper_MacroEntry e = hid_remapper_MacroEntry_init_zero;
    e.usages.funcs.decode = decode_fixed32_list;
    e.usages.arg = &usages;
    e.collections.funcs.decode = decode_fixed32_list;
    e.collections.arg = &collections;
    e.values.funcs.decode = decode_sint32_list;
    e.values.arg = &values;
    if (!pb_decode(stream, hid_remapper_MacroEntry_fields, &e)) {
        return false;
    }
    auto& entry = entries->emplace_back();
    entry.reserve(usages.size());
    for (size_t i = 0; i < usages.size(); i++) {
        uint8_t tlc = (i < collections.size()) ? intern_tlc(collections[i]) : 0;
        int32_t value = (i < values.size()) ? values[i] : 1;
        if ((value < -MACRO_VALUE_MAX) || (value > MACRO_VALUE_MAX)) {
            return false;
        }
        entry.push_back((macro_usage_t){ .usage = usages[i], .tlc = canonical_tlc(usages[i], tlc), .value = value });
    }
    return true;
}

static bool decode_macro(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* staged = (staged_config_t*) *arg;
    macro_t macro;
    hid_remapper_Macro m = hid_remapper_Macro_init_zero;
    m.entries.funcs.decode = decode_macro_entry;
    m.entries.arg = &macro.entries;
    if (!pb_decode(stream, hid_remapper_Macro_fields, &m)) {
        return false;
    }
    if ((m.index >= MAX_MACROS) || (m.entry_duration > 0xFFFF)) {
        return false;
    }
    macro.entry_duration = m.entry_duration;
    macro.repeating = m.repeating;
    if (m.index >= staged->macros.size()) {
        staged->macros.resize(m.index + 1);
    }
    staged->macros[m.index] = std::move(macro);
    return true;
}

static bool decode_expression(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* staged = (staged_config_t*) *arg;
    std::vector<uint32_t> ops;
    std::vector<uint32_t> operands;
    std::vector<uint32_t> operand_collections;
    hid_remapper_Expression e = hid_remapper_Expression_init_zero;
    e.ops.funcs.decode = decode_varint_list;
    e.ops.arg = &ops;
    e.operands.funcs.decode = decode_fixed32_list;
    e.operands.arg = &operands;
    e.operand_collections.funcs.decode = decode_fixed32_list;
    e.operand_collections.arg = &operand_collections;
    if (!pb_decode(stream, hid_remapper_Expression_fields, &e)) {
        return false;
    }
    if (e.index >= MAX_EXPRESSIONS) {
        return false;
    }

    std::vector<expr_elem_t> elems;
    elems.reserve(ops.size() - std::count(ops.begin(), ops.end(), (uint32_t) Op::COMMENT));
    size_t next_operand = 0;
    size_t next_usage = 0;
    for (uint32_t op : ops) {
        if (op > MAX_OP) {
            return false;
        }
        if ((Op) op == Op::COMMENT) {
            continue;
        }
        uint32_t val = 0;
        uint8_t tlc = 0;
        if (op_has_operand((Op) op)) {
            if (next_operand >= operands.size()) {
                return false;
            }
            val = operands[next_operand++];
        }
        if (op_pushes_usage((Op) op)) {
            if (next_usage < operand_collections.size()) {
                tlc = intern_tlc(operand_collections[next_usage]);
            }
            tlc = canonical_tlc(val, tlc);
            next_usage++;
        }
        elems.push_back((expr_elem_t){ .op = (Op) op, .tlc = tlc, .val = val });
    }
    if (next_operand != operands.size()) {
        return false;
    }

    if (e.index >= staged->expressions.size()) {
        staged->expressions.resize(e.index + 1);
    }
    staged->expressions[e.index] = std::move(elems);
    return true;
}

static bool decode_quirk(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* staged = (staged_config_t*) *arg;
    hid_remapper_Quirk q = hid_remapper_Quirk_init_zero;
    if (!pb_decode(stream, hid_remapper_Quirk_fields, &q)) {
        return false;
    }
    if ((q.vendor_id > 0xFFFF) || (q.product_id > 0xFFFF) || (q.interface > 0xFF) ||
        (q.report_id > 0xFF) || (q.bitpos > 0xFFFF) || (q.size > QUIRK_SIZE_MASK)) {
        return false;
    }
    tlc_quirk_t quirk = { (quirk_t){
        .vendor_id = (uint16_t) q.vendor_id,
        .product_id = (uint16_t) q.product_id,
        .interface = (uint8_t) q.interface,
        .report_id = (uint8_t) q.report_id,
        .usage = q.usage,
        .bitpos = (uint16_t) q.bitpos,
        .size_flags = (uint8_t) (q.size |
                                 (q.relative ? QUIRK_FLAG_RELATIVE_MASK : 0) |
                                 (q.is_signed ? QUIRK_FLAG_SIGNED_MASK : 0)),
    } };
    quirk.tlc = q.has_collection ? intern_tlc(q.collection) : (uint8_t) 0;
    staged->quirks.push_back(quirk);
    return true;
}

static bool decode_bytes(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* bytes = (std::vector<uint8_t>*) *arg;
    if (stream->bytes_left > CUSTOM_DESCRIPTOR_MAX_SIZE) {
        return false;
    }
    bytes->resize(stream->bytes_left);
    return pb_read(stream, bytes->data(), bytes->size());
}

static ApplyConfigResult decode_config(const uint8_t* data, uint32_t len, staged_config_t& staged) {
    hid_remapper_Config c = hid_remapper_Config_init_zero;
    c.mappings.funcs.decode = decode_mapping;
    c.mappings.arg = &staged;
    c.macros.funcs.decode = decode_macro;
    c.macros.arg = &staged;
    c.expressions.funcs.decode = decode_expression;
    c.expressions.arg = &staged;
    c.quirks.funcs.decode = decode_quirk;
    c.quirks.arg = &staged;
    c.custom_descriptor.funcs.decode = decode_bytes;
    c.custom_descriptor.arg = &staged.custom_descriptor;

    pb_istream_t stream = pb_istream_from_buffer(data, len);
    if (!pb_decode(&stream, hid_remapper_Config_fields, &c)) {
        printf("config: decode failed: %s\n", PB_GET_ERROR(&stream));
        return ApplyConfigResult::INVALID;
    }
    if (c.has_config_version && (c.config_version > CONFIG_PB_VERSION)) {
        printf("config: version %u is newer than this firmware's (%u)\n", (unsigned) c.config_version, CONFIG_PB_VERSION);
        return ApplyConfigResult::NEWER_VERSION;
    }

    if (c.has_unmapped_passthrough_layer_mask) {
        if (c.unmapped_passthrough_layer_mask > 0xFF) {
            return ApplyConfigResult::INVALID;
        }
        staged.unmapped_passthrough_layer_mask = c.unmapped_passthrough_layer_mask;
    }
    if (c.has_partial_scroll_timeout_us) {
        staged.partial_scroll_timeout = c.partial_scroll_timeout_us;
    }
    if (c.has_tap_hold_threshold_us) {
        staged.tap_hold_threshold = c.tap_hold_threshold_us;
    }
    if (c.has_gpio_debounce_time_ms) {
        if (c.gpio_debounce_time_ms > 0xFF) {
            return ApplyConfigResult::INVALID;
        }
        staged.gpio_debounce_time = c.gpio_debounce_time_ms * 1000;
    }
    if (c.has_interval_override) {
        if (c.interval_override > 0xFF) {
            return ApplyConfigResult::INVALID;
        }
        staged.interval_override = c.interval_override;
    }
    if (c.has_our_descriptor_number) {
        // Like the legacy config, fall back to the first descriptor rather
        // than rejecting the whole config.
        staged.our_descriptor_number = (c.our_descriptor_number < NOUR_DESCRIPTORS) ? c.our_descriptor_number : 0;
    }
    if (c.has_boot_protocol) {
        if (c.boot_protocol > BOOT_PROTOCOL_MOUSE) {
            return ApplyConfigResult::INVALID;
        }
        staged.boot_protocol = c.boot_protocol;
    }
    if (c.has_ignore_auth_dev_inputs) {
        staged.ignore_auth_dev_inputs = c.ignore_auth_dev_inputs;
    }
    if (c.has_gpio_output_mode) {
        staged.gpio_output_mode = c.gpio_output_mode ? 1 : 0;
    }
    if (c.has_normalize_gamepad_inputs) {
        staged.normalize_gamepad_inputs = c.normalize_gamepad_inputs;
    }
    if (c.has_lock_configuration) {
        staged.lock_configuration = c.lock_configuration;
    }
    if (c.has_custom_vendor_id) {
        if (c.custom_vendor_id > 0xFFFF) {
            return ApplyConfigResult::INVALID;
        }
        staged.custom_vendor_id = c.custom_vendor_id;
    }
    if (c.has_custom_product_id) {
        if (c.custom_product_id > 0xFFFF) {
            return ApplyConfigResult::INVALID;
        }
        staged.custom_product_id = c.custom_product_id;
    }
    // The custom descriptor is only checked when it's selected, so that one
    // that's being worked on can be kept while using another device type.
    if ((staged.our_descriptor_number == CUSTOM_DESCRIPTOR_NUMBER) &&
        !validate_custom_descriptor(staged.custom_descriptor.data(), staged.custom_descriptor.size())) {
        printf("config: custom descriptor doesn't validate\n");
        return ApplyConfigResult::INVALID;
    }

    return ApplyConfigResult::OK;
}

// Back to its defaults, constructed in place: a temporary staged_config_t
// would take a big part of the stack (the Bluetooth version's is 2 KB).
static void reset_staged(staged_config_t& staged) {
    staged.~staged_config_t();
    new (&staged) staged_config_t();
}

ApplyConfigResult apply_config_pb(const uint8_t* data, uint32_t len, bool at_boot) {
    // Static because it's big-ish and would otherwise live on the stack.
    static staged_config_t staged;
    reset_staged(staged);

    ApplyConfigResult result = decode_config(data, len, staged);
    if (result != ApplyConfigResult::OK) {
        return result;
    }

    config_mappings.swap(staged.mappings);

    my_mutex_enter(MutexId::MACROS);
    macros.swap(staged.macros);
    macros.shrink_to_fit();
    my_mutex_exit(MutexId::MACROS);

    my_mutex_enter(MutexId::EXPRESSIONS);
    expressions.swap(staged.expressions);
    expressions.shrink_to_fit();
    my_mutex_exit(MutexId::EXPRESSIONS);

    my_mutex_enter(MutexId::QUIRKS);
    quirks.swap(staged.quirks);
    my_mutex_exit(MutexId::QUIRKS);

    unmapped_passthrough_layer_mask = staged.unmapped_passthrough_layer_mask;
    partial_scroll_timeout = staged.partial_scroll_timeout;
    tap_hold_threshold = staged.tap_hold_threshold;
    gpio_debounce_time = staged.gpio_debounce_time;
    uint8_t prev_interval_override = interval_override;
    interval_override = staged.interval_override;
    if (!at_boot && (prev_interval_override != interval_override)) {
        interval_override_updated();
    }
    // Like the legacy config, a descriptor change takes effect after a reboot.
    our_descriptor_number = staged.our_descriptor_number;
    boot_protocol = staged.boot_protocol;
    ignore_auth_dev_inputs = staged.ignore_auth_dev_inputs;
    gpio_output_mode = staged.gpio_output_mode;
    normalize_gamepad_inputs = staged.normalize_gamepad_inputs;
    // Takes effect after a restart (see config_pb_init()).
    lock_configuration = staged.lock_configuration;
    custom_descriptor.swap(staged.custom_descriptor);
    custom_vendor_id = staged.custom_vendor_id;
    custom_product_id = staged.custom_product_id;
    if (!at_boot) {
        update_custom_descriptor_stale();
    }

    // Free the old config.
    reset_staged(staged);

    return ApplyConfigResult::OK;
}

// Encoding (from the current config)

static bool encode_mappings(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    for (auto const& mapping : config_mappings) {
        hid_remapper_Mapping m = hid_remapper_Mapping_init_zero;
        m.source_usage = mapping.source_usage;
        m.target_usage = mapping.target_usage;
        if (mapping.scaling != (int32_t) DEFAULT_SCALING) {
            m.has_scaling = true;
            m.scaling = mapping.scaling;
        }
        m.layer_mask = mapping.layer_mask;
        m.sticky = (mapping.flags & MAPPING_FLAG_STICKY) != 0;
        m.tap = (mapping.flags & MAPPING_FLAG_TAP) != 0;
        m.hold = (mapping.flags & MAPPING_FLAG_HOLD) != 0;
        m.source_port = mapping.source_port;
        m.target_port = mapping.target_port;
        if (mapping.source_tlc != 0) {
            m.has_source_collection = true;
            m.source_collection = tlc_usage(mapping.source_tlc);
        }
        if (mapping.target_tlc != 0) {
            m.has_target_collection = true;
            m.target_collection = tlc_usage(mapping.target_tlc);
        }
        if (!pb_encode_tag_for_field(stream, field) ||
            !pb_encode_submessage(stream, hid_remapper_Mapping_fields, &m)) {
            return false;
        }
    }
    return true;
}

// A macro entry's usages, or (only if any of them has one) their top-level collections.
template <bool collections>
static bool encode_macro_usages(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    auto* entry = (const std::vector<macro_usage_t>*) *arg;
    bool any = !entry->empty();
    if (collections) {
        any = false;
        for (auto const& item : *entry) {
            any |= (item.tlc != 0);
        }
    }
    if (!any) {
        return true;
    }
    if (!pb_encode_tag(stream, PB_WT_STRING, field->tag) ||
        !pb_encode_varint(stream, entry->size() * 4)) {
        return false;
    }
    for (auto const& item : *entry) {
        uint32_t value = collections ? tlc_usage(item.tlc) : item.usage;
        if (!pb_encode_fixed32(stream, &value)) {
            return false;
        }
    }
    return true;
}

// Only if any of them isn't 1.
static bool encode_macro_values(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    auto* entry = (const std::vector<macro_usage_t>*) *arg;
    pb_ostream_t sizing = PB_OSTREAM_SIZING;
    bool any = false;
    for (auto const& item : *entry) {
        pb_encode_svarint(&sizing, item.value);
        any |= (item.value != 1);
    }
    if (!any) {
        return true;
    }
    if (!pb_encode_tag(stream, PB_WT_STRING, field->tag) ||
        !pb_encode_varint(stream, sizing.bytes_written)) {
        return false;
    }
    for (auto const& item : *entry) {
        if (!pb_encode_svarint(stream, item.value)) {
            return false;
        }
    }
    return true;
}

static bool encode_macro_entries(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    auto* entries = (const std::vector<std::vector<macro_usage_t>>*) *arg;
    for (auto const& entry : *entries) {
        hid_remapper_MacroEntry e = hid_remapper_MacroEntry_init_zero;
        e.usages.funcs.encode = encode_macro_usages<false>;
        e.usages.arg = (void*) &entry;
        e.collections.funcs.encode = encode_macro_usages<true>;
        e.collections.arg = (void*) &entry;
        e.values.funcs.encode = encode_macro_values;
        e.values.arg = (void*) &entry;
        // Empty entries are written too: they're steps of the macro.
        if (!pb_encode_tag_for_field(stream, field) ||
            !pb_encode_submessage(stream, hid_remapper_MacroEntry_fields, &e)) {
            return false;
        }
    }
    return true;
}

static bool encode_macros(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    for (uint32_t i = 0; i < macros.size(); i++) {
        if (macros[i].empty()) {
            continue;
        }
        hid_remapper_Macro m = hid_remapper_Macro_init_zero;
        m.index = i;
        m.entries.funcs.encode = encode_macro_entries;
        m.entries.arg = (void*) &macros[i].entries;
        m.entry_duration = macros[i].entry_duration;
        m.repeating = macros[i].repeating;
        if (!pb_encode_tag_for_field(stream, field) ||
            !pb_encode_submessage(stream, hid_remapper_Macro_fields, &m)) {
            return false;
        }
    }
    return true;
}

static bool encode_expr_ops(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    auto* elems = (const std::vector<expr_elem_t>*) *arg;
    pb_ostream_t sizing = PB_OSTREAM_SIZING;
    for (auto const& elem : *elems) {
        pb_encode_varint(&sizing, (uint8_t) elem.op);
    }
    if (!pb_encode_tag(stream, PB_WT_STRING, field->tag) ||
        !pb_encode_varint(stream, sizing.bytes_written)) {
        return false;
    }
    for (auto const& elem : *elems) {
        if (!pb_encode_varint(stream, (uint8_t) elem.op)) {
            return false;
        }
    }
    return true;
}

static bool encode_expr_operands(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    auto* elems = (const std::vector<expr_elem_t>*) *arg;
    uint32_t count = 0;
    for (auto const& elem : *elems) {
        if (op_has_operand(elem.op)) {
            count++;
        }
    }
    if (count == 0) {
        return true;
    }
    if (!pb_encode_tag(stream, PB_WT_STRING, field->tag) ||
        !pb_encode_varint(stream, count * 4)) {
        return false;
    }
    for (auto const& elem : *elems) {
        if (op_has_operand(elem.op)) {
            if (!pb_encode_fixed32(stream, &elem.val)) {
                return false;
            }
        }
    }
    return true;
}

// One per op_pushes_usage(), only if any of them has a top-level collection.
static bool encode_expr_operand_collections(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    auto* elems = (const std::vector<expr_elem_t>*) *arg;
    uint32_t count = 0;
    bool any = false;
    for (auto const& elem : *elems) {
        if (op_pushes_usage(elem.op)) {
            count++;
            any |= (elem.tlc != 0);
        }
    }
    if (!any) {
        return true;
    }
    if (!pb_encode_tag(stream, PB_WT_STRING, field->tag) ||
        !pb_encode_varint(stream, count * 4)) {
        return false;
    }
    for (auto const& elem : *elems) {
        if (op_pushes_usage(elem.op)) {
            uint32_t collection = tlc_usage(elem.tlc);
            if (!pb_encode_fixed32(stream, &collection)) {
                return false;
            }
        }
    }
    return true;
}

static bool encode_expressions(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    for (uint32_t i = 0; i < expressions.size(); i++) {
        if (expressions[i].empty()) {
            continue;
        }
        hid_remapper_Expression e = hid_remapper_Expression_init_zero;
        e.index = i;
        e.ops.funcs.encode = encode_expr_ops;
        e.ops.arg = (void*) &expressions[i];
        e.operands.funcs.encode = encode_expr_operands;
        e.operands.arg = (void*) &expressions[i];
        e.operand_collections.funcs.encode = encode_expr_operand_collections;
        e.operand_collections.arg = (void*) &expressions[i];
        if (!pb_encode_tag_for_field(stream, field) ||
            !pb_encode_submessage(stream, hid_remapper_Expression_fields, &e)) {
            return false;
        }
    }
    return true;
}

static bool encode_quirks(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    for (auto const& quirk : quirks) {
        hid_remapper_Quirk q = hid_remapper_Quirk_init_zero;
        q.vendor_id = quirk.vendor_id;
        q.product_id = quirk.product_id;
        q.interface = quirk.interface;
        q.report_id = quirk.report_id;
        q.usage = quirk.usage;
        q.bitpos = quirk.bitpos;
        q.size = quirk.size_flags & QUIRK_SIZE_MASK;
        q.relative = (quirk.size_flags & QUIRK_FLAG_RELATIVE_MASK) != 0;
        q.is_signed = (quirk.size_flags & QUIRK_FLAG_SIGNED_MASK) != 0;
        if (quirk.tlc != 0) {
            q.has_collection = true;
            q.collection = tlc_usage(quirk.tlc);
        }
        if (!pb_encode_tag_for_field(stream, field) ||
            !pb_encode_submessage(stream, hid_remapper_Quirk_fields, &q)) {
            return false;
        }
    }
    return true;
}

static bool encode_custom_descriptor(pb_ostream_t* stream, const pb_field_t* field, void* const* arg) {
    if (custom_descriptor.empty()) {
        return true;
    }
    return pb_encode_tag_for_field(stream, field) &&
           pb_encode_string(stream, custom_descriptor.data(), custom_descriptor.size());
}

static void fill_config_message(hid_remapper_Config* c) {
    *c = hid_remapper_Config_init_zero;
    c->mappings.funcs.encode = encode_mappings;
    c->macros.funcs.encode = encode_macros;
    c->expressions.funcs.encode = encode_expressions;
    c->quirks.funcs.encode = encode_quirks;
    c->has_config_version = true;
    c->config_version = CONFIG_PB_VERSION;

    // Settings are written even when they're at their defaults, so that a
    // future change of a default doesn't change an existing config.
    c->has_unmapped_passthrough_layer_mask = true;
    c->unmapped_passthrough_layer_mask = unmapped_passthrough_layer_mask;
    c->has_partial_scroll_timeout_us = true;
    c->partial_scroll_timeout_us = partial_scroll_timeout;
    c->has_tap_hold_threshold_us = true;
    c->tap_hold_threshold_us = tap_hold_threshold;
    c->has_gpio_debounce_time_ms = true;
    c->gpio_debounce_time_ms = gpio_debounce_time / 1000;
    c->has_interval_override = true;
    c->interval_override = interval_override;
    c->has_our_descriptor_number = true;
    c->our_descriptor_number = our_descriptor_number;
    c->has_boot_protocol = true;
    c->boot_protocol = boot_protocol;
    c->has_ignore_auth_dev_inputs = true;
    c->ignore_auth_dev_inputs = ignore_auth_dev_inputs;
    c->has_gpio_output_mode = true;
    c->gpio_output_mode = gpio_output_mode;
    c->has_normalize_gamepad_inputs = true;
    c->normalize_gamepad_inputs = normalize_gamepad_inputs;
    c->has_lock_configuration = true;
    c->lock_configuration = lock_configuration;
    c->custom_descriptor.funcs.encode = encode_custom_descriptor;
    if (custom_vendor_id != 0) {
        c->has_custom_vendor_id = true;
        c->custom_vendor_id = custom_vendor_id;
    }
    if (custom_product_id != 0) {
        c->has_custom_product_id = true;
        c->custom_product_id = custom_product_id;
    }
}

struct slot_ostream_state_t {
    SlotPair* slots;
    uint32_t offset;
    uint32_t crc;
};

static bool slot_write_callback(pb_ostream_t* stream, const pb_byte_t* buf, size_t count) {
    auto* state = (slot_ostream_state_t*) stream->state;
    state->crc = crc32_update(state->crc, buf, count);
    // Not stream->bytes_written: nanopb writes submessages through a
    // substream that shares this callback but counts from zero.
    uint32_t offset = state->offset;
    state->offset += count;
    return state->slots->write_chunk(offset, buf, count) == StorageResult::OK;
}

PersistConfigReturnCode persist_config_pb() {
    hid_remapper_Config c;
    fill_config_message(&c);

    my_mutex_enter(MutexId::MACROS);
    my_mutex_enter(MutexId::EXPRESSIONS);
    my_mutex_enter(MutexId::QUIRKS);

    PersistConfigReturnCode ret = PersistConfigReturnCode::FAILED;
    size_t size;
    StorageResult result;
    if (!pb_get_encoded_size(&size, hid_remapper_Config_fields, &c)) {
        printf("config: sizing failed\n");
    } else if ((result = slots.write_begin(size)) != StorageResult::OK) {
        printf("config: write_begin failed (%d, %u bytes)\n", (int) result, (unsigned) size);
        if (result == StorageResult::TOO_BIG) {
            ret = PersistConfigReturnCode::CONFIG_TOO_BIG;
        }
    } else {
        slot_ostream_state_t state = { .slots = &slots, .offset = 0, .crc = 0 };
        pb_ostream_t stream = {
            .callback = slot_write_callback,
            .state = &state,
            .max_size = size,
            .bytes_written = 0,
        };
        if (!pb_encode(&stream, hid_remapper_Config_fields, &c)) {
            printf("config: encode failed: %s\n", PB_GET_ERROR(&stream));
            slots.abort();
        } else if ((result = slots.write_finish(state.crc)) != StorageResult::OK) {
            printf("config: write_finish failed (%d)\n", (int) result);
            slots.abort();
        } else if ((result = slots.commit(true)) != StorageResult::OK) {
            printf("config: commit failed (%d)\n", (int) result);
            slots.abort();
        } else {
            ret = PersistConfigReturnCode::SUCCESS;
        }
    }

    my_mutex_exit(MutexId::QUIRKS);
    my_mutex_exit(MutexId::EXPRESSIONS);
    my_mutex_exit(MutexId::MACROS);

    return ret;
}

static void load_config_at_boot(const uint8_t* legacy_config) {
    slots.init();

    if (slots.has_persisted()) {
        // A config from newer firmware is left in flash as it is, unless the
        // user writes another one.
        if (apply_config_pb(slots.running_data(), slots.running_length(), true) != ApplyConfigResult::OK) {
            printf("config: stored config can't be loaded, using defaults\n");
        }
        return;
    }

    if ((legacy_config != nullptr) && load_config(legacy_config)) {
        printf("config: importing legacy config\n");
        // Before the setting, the mouse and keyboard device types were boot keyboards.
        boot_protocol = (our_descriptor_number <= 1) ? BOOT_PROTOCOL_KEYBOARD : BOOT_PROTOCOL_NONE;
        PersistConfigReturnCode ret = persist_config_pb();
        if (ret != PersistConfigReturnCode::SUCCESS) {
            printf("config: writing imported config failed (%d)\n", (int) ret);
        }
    }
}

void config_pb_init(const uint8_t* legacy_config) {
    load_config_at_boot(legacy_config);
    bool unlocked = take_unlock_flag();
    config_interface_enabled = !lock_configuration || unlocked;
}
