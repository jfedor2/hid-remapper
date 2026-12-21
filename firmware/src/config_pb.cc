#include "config_pb.h"

#include <algorithm>
#include <cstdio>
#include <new>
#include <utility>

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

static const uint32_t DEFAULT_SCALING = 1000;
static const uint8_t MAX_OP = (uint8_t) Op::MACROQ;

// Everything a Config message sets that isn't in the config storage. Starts out with
// the defaults.
struct staged_config_t {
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
    bool force_high_resolution_scroll = false;
    const uint8_t* custom_descriptor = nullptr;  // in the message
    uint16_t custom_descriptor_length = 0;
    uint16_t custom_vendor_id = 0;
    uint16_t custom_product_id = 0;
};

// Decoding
//
// The message is decoded twice, see config_builder_t. Nothing is copied aside: the
// packed arrays and the custom descriptor are read where they are in the message.

static const uint8_t* message_start;
static const uint8_t* message_end;

// Where a packed array is in the message.
struct packed_t {
    const uint8_t* data = nullptr;
    size_t len = 0;
};

static bool record_packed(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* packed = (packed_t*) *arg;
    const uint8_t* data = (const uint8_t*) stream->state;
    // Not packed (nanopb gives us a copy of the one value then), or in more than one piece.
    if ((data < message_start) || (data + stream->bytes_left > message_end) || (packed->data != nullptr)) {
        return false;
    }
    packed->data = data;
    packed->len = stream->bytes_left;
    return pb_read(stream, nullptr, stream->bytes_left);
}

// Reads a packed array's values one by one.
struct packed_reader_t {
    pb_istream_t stream;

    packed_reader_t(const packed_t& packed)
        : stream(pb_istream_from_buffer(packed.data, packed.len)) {
    }
    bool more() const { return stream.bytes_left > 0; }
    bool fixed32(uint32_t* value) { return pb_decode_fixed32(&stream, value); }
    bool varint32(uint32_t* value) { return pb_decode_varint32(&stream, value); }
    bool sint32(int32_t* value) {
        int64_t v;
        if (!pb_decode_svarint(&stream, &v) || (v < INT32_MIN) || (v > INT32_MAX)) {
            return false;
        }
        *value = v;
        return true;
    }
};

static bool decode_mapping(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* builder = (config_builder_t*) *arg;
    hid_remapper_Mapping m = hid_remapper_Mapping_init_zero;
    if (!pb_decode(stream, hid_remapper_Mapping_fields, &m)) {
        return false;
    }
    if ((m.layer_mask > 0xFF) || (m.source_port > 0xFFFF) || (m.target_port > 0xFFFF)) {
        return false;
    }
    builder->add_mapping((mapping_config_t){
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

static bool decode_macro_entry(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* builder = (config_builder_t*) *arg;
    packed_t usages;
    packed_t collections;
    packed_t values;
    hid_remapper_MacroEntry e = hid_remapper_MacroEntry_init_zero;
    e.usages.funcs.decode = record_packed;
    e.usages.arg = &usages;
    e.collections.funcs.decode = record_packed;
    e.collections.arg = &collections;
    e.values.funcs.decode = record_packed;
    e.values.arg = &values;
    if (!pb_decode(stream, hid_remapper_MacroEntry_fields, &e)) {
        return false;
    }
    builder->start_macro_entry();
    packed_reader_t usage_reader(usages);
    packed_reader_t collection_reader(collections);
    packed_reader_t value_reader(values);
    while (usage_reader.more()) {
        uint32_t usage;
        uint32_t collection = 0;
        int32_t value = 1;
        if (!usage_reader.fixed32(&usage) ||
            (collection_reader.more() && !collection_reader.fixed32(&collection)) ||
            (value_reader.more() && !value_reader.sint32(&value))) {
            return false;
        }
        if ((value < -MACRO_VALUE_MAX) || (value > MACRO_VALUE_MAX)) {
            return false;
        }
        uint8_t tlc = (collections.data != nullptr) ? intern_tlc(collection) : 0;
        builder->add_macro_item((macro_usage_t){ .usage = usage, .tlc = canonical_tlc(usage, tlc), .value = value });
    }
    // what's left of the other two (if they're longer) has to be valid too
    uint32_t ignored;
    int32_t ignored_value;
    while (collection_reader.more()) {
        if (!collection_reader.fixed32(&ignored)) {
            return false;
        }
    }
    while (value_reader.more()) {
        if (!value_reader.sint32(&ignored_value)) {
            return false;
        }
    }
    return true;
}

static bool decode_macro(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* builder = (config_builder_t*) *arg;
    hid_remapper_Macro m = hid_remapper_Macro_init_zero;
    m.entries.funcs.decode = decode_macro_entry;
    m.entries.arg = builder;
    builder->start_macro();
    if (!pb_decode(stream, hid_remapper_Macro_fields, &m)) {
        return false;
    }
    if ((m.index >= MAX_MACROS) || (m.entry_duration > 0xFFFF)) {
        return false;
    }
    builder->end_macro(m.index, m.entry_duration, m.repeating);
    return true;
}

static bool decode_expression(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* builder = (config_builder_t*) *arg;
    packed_t ops;
    packed_t operands;
    packed_t operand_collections;
    hid_remapper_Expression e = hid_remapper_Expression_init_zero;
    e.ops.funcs.decode = record_packed;
    e.ops.arg = &ops;
    e.operands.funcs.decode = record_packed;
    e.operands.arg = &operands;
    e.operand_collections.funcs.decode = record_packed;
    e.operand_collections.arg = &operand_collections;
    if (!pb_decode(stream, hid_remapper_Expression_fields, &e)) {
        return false;
    }
    if (e.index >= MAX_EXPRESSIONS) {
        return false;
    }

    builder->start_expression();
    packed_reader_t op_reader(ops);
    packed_reader_t operand_reader(operands);
    packed_reader_t collection_reader(operand_collections);
    while (op_reader.more()) {
        uint32_t op;
        if (!op_reader.varint32(&op) || (op > MAX_OP)) {
            return false;
        }
        if ((Op) op == Op::COMMENT) {
            continue;
        }
        uint32_t val = 0;
        uint8_t tlc = 0;
        if (op_has_operand((Op) op)) {
            if (!operand_reader.more() || !operand_reader.fixed32(&val)) {
                return false;
            }
        }
        if (op_pushes_usage((Op) op)) {
            if (collection_reader.more()) {
                uint32_t collection;
                if (!collection_reader.fixed32(&collection)) {
                    return false;
                }
                tlc = intern_tlc(collection);
            }
            tlc = canonical_tlc(val, tlc);
        }
        builder->add_expr_op((expr_elem_t){ .op = (Op) op, .tlc = tlc, .val = val });
    }
    if (operand_reader.more()) {
        return false;
    }
    builder->end_expression(e.index);
    return true;
}

static bool decode_quirk(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* builder = (config_builder_t*) *arg;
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
    builder->add_quirk(quirk);
    return true;
}

static bool decode_bytes(pb_istream_t* stream, const pb_field_t* field, void** arg) {
    auto* staged = (staged_config_t*) *arg;
    const uint8_t* data = (const uint8_t*) stream->state;
    if ((stream->bytes_left > CUSTOM_DESCRIPTOR_MAX_SIZE) || (data < message_start) || (data + stream->bytes_left > message_end)) {
        return false;
    }
    staged->custom_descriptor = data;
    staged->custom_descriptor_length = stream->bytes_left;
    return pb_read(stream, nullptr, stream->bytes_left);
}

static ApplyConfigResult decode_config(const uint8_t* data, uint32_t len, staged_config_t& staged, config_builder_t& builder) {
    hid_remapper_Config c = hid_remapper_Config_init_zero;
    c.mappings.funcs.decode = decode_mapping;
    c.mappings.arg = &builder;
    c.macros.funcs.decode = decode_macro;
    c.macros.arg = &builder;
    c.expressions.funcs.decode = decode_expression;
    c.expressions.arg = &builder;
    c.quirks.funcs.decode = decode_quirk;
    c.quirks.arg = &builder;
    c.custom_descriptor.funcs.decode = decode_bytes;
    c.custom_descriptor.arg = &staged;

    message_start = data;
    message_end = data + len;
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
    if (c.has_force_high_resolution_scroll) {
        staged.force_high_resolution_scroll = c.force_high_resolution_scroll;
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
        !validate_custom_descriptor(staged.custom_descriptor, staged.custom_descriptor_length)) {
        printf("config: custom descriptor doesn't validate\n");
        return ApplyConfigResult::INVALID;
    }

    return ApplyConfigResult::OK;
}

ApplyConfigResult apply_config_pb(const uint8_t* data, uint32_t len, bool at_boot) {
    // Static because it would otherwise take a part of the stack.
    static staged_config_t staged;
    static config_builder_t builder;

    staged = staged_config_t();
    builder = config_builder_t();
    ApplyConfigResult result = decode_config(data, len, staged, builder);
    if (result != ApplyConfigResult::OK) {
        return result;
    }
    if (!builder.start_fill()) {
        printf("config: too big (%lu units, %u allowed)\n", (unsigned long) builder.units(), CONFIG_UNITS);
        return ApplyConfigResult::TOO_BIG;
    }
    // The same message decodes the same way again; this time it goes in the storage.
    staged = staged_config_t();
    result = decode_config(data, len, staged, builder);
    if (staged.custom_descriptor != nullptr) {
        builder.set_custom_descriptor(staged.custom_descriptor, staged.custom_descriptor_length);
    }
    builder.finish();
    if (result != ApplyConfigResult::OK) {  // can't happen
        return result;
    }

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
    force_high_resolution_scroll = staged.force_high_resolution_scroll;
    if (!at_boot) {
        update_resolution_multiplier();
    }
    // Takes effect after a restart (see config_pb_init()).
    lock_configuration = staged.lock_configuration;
    custom_vendor_id = staged.custom_vendor_id;
    custom_product_id = staged.custom_product_id;
    if (!at_boot) {
        update_custom_descriptor_stale();
    }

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
    auto* entry = (const config_span_t<macro_usage_t>*) *arg;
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
    auto* entry = (const config_span_t<macro_usage_t>*) *arg;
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
    auto* entries = (const macro_entries_t*) *arg;
    for (auto entry : *entries) {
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
    auto* elems = (const config_span_t<expr_elem_t>*) *arg;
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
    auto* elems = (const config_span_t<expr_elem_t>*) *arg;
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
    auto* elems = (const config_span_t<expr_elem_t>*) *arg;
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
        auto expr = expressions[i];
        if (expr.empty()) {
            continue;
        }
        hid_remapper_Expression e = hid_remapper_Expression_init_zero;
        e.index = i;
        e.ops.funcs.encode = encode_expr_ops;
        e.ops.arg = (void*) &expr;
        e.operands.funcs.encode = encode_expr_operands;
        e.operands.arg = (void*) &expr;
        e.operand_collections.funcs.encode = encode_expr_operand_collections;
        e.operand_collections.arg = (void*) &expr;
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
    c->has_force_high_resolution_scroll = true;
    c->force_high_resolution_scroll = force_high_resolution_scroll;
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
