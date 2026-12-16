#include "config_store.h"

#include <algorithm>
#include <cstring>

#include "platform.h"

// The most a unit's worth of anything takes: 8 macro items (or entries).
#define BYTES_PER_UNIT (8 * sizeof(macro_usage_t))
static_assert(sizeof(mapping_config_t) <= BYTES_PER_UNIT);
static_assert(4 * sizeof(expr_elem_t) <= BYTES_PER_UNIT);
static_assert(sizeof(macro_entry_t) <= sizeof(macro_usage_t));
// and room for aligning the four parts
#define CONFIG_STORAGE_SIZE (CONFIG_UNITS * BYTES_PER_UNIT + 4 * 8)

alignas(8) static uint8_t storage[CONFIG_STORAGE_SIZE];
static tlc_quirk_t quirk_storage[MAX_QUIRKS];

macro_entry_t* config_macro_entries = (macro_entry_t*) storage;
macro_usage_t* config_macro_items = (macro_usage_t*) storage;
expr_elem_t* config_expr_ops = (expr_elem_t*) storage;

config_span_t<mapping_config_t> config_mappings = { (mapping_config_t*) storage, 0 };
macros_t macros;
expressions_t expressions;
config_span_t<tlc_quirk_t> quirks = { quirk_storage, 0 };
custom_descriptor_t custom_descriptor;

static uint32_t units(uint32_t nmappings, uint32_t nspecial_mappings, uint32_t nentries, uint32_t nitems, uint32_t nops) {
    return nmappings + nspecial_mappings + (nentries + nitems + 7) / 8 + (nops + 3) / 4;
}

static bool is_special(const mapping_config_t& mapping) {
    return (mapping.flags & (MAPPING_FLAG_STICKY | MAPPING_FLAG_TAP | MAPPING_FLAG_HOLD)) != 0;
}

uint32_t config_builder_t::units() const {
    return ::units(nmappings, nspecial_mappings, nentries, nitems, nops);
}

static size_t align8(size_t n) {
    return (n + 7) & ~(size_t) 7;
}

bool config_builder_t::start_fill() {
    if (over || (units() > CONFIG_UNITS)) {
        return false;
    }
    size_t offset = 0;
    mapping_config_t* mappings = (mapping_config_t*) (storage + offset);
    offset = align8(offset + nmappings * sizeof(mapping_config_t));
    macro_entry_t* entries = (macro_entry_t*) (storage + offset);
    offset = align8(offset + nentries * sizeof(macro_entry_t));
    macro_usage_t* items = (macro_usage_t*) (storage + offset);
    offset = align8(offset + nitems * sizeof(macro_usage_t));
    expr_elem_t* ops = (expr_elem_t*) (storage + offset);
    offset = align8(offset + nops * sizeof(expr_elem_t));
    if (offset > sizeof(storage)) {  // can't happen, see BYTES_PER_UNIT
        return false;
    }

    my_mutex_enter(MutexId::MACROS);
    my_mutex_enter(MutexId::EXPRESSIONS);
    my_mutex_enter(MutexId::QUIRKS);
    fill = true;
    config_mappings = { mappings, 0 };
    config_macro_entries = entries;
    config_macro_items = items;
    config_expr_ops = ops;
    for (auto& macro : macros.items) {
        macro = macro_t();
    }
    macros.n = 0;
    for (auto& expression : expressions.items) {
        expression = expression_t();
    }
    expressions.n = 0;
    quirks.n = 0;
    custom_descriptor.n = 0;
    nmappings = nspecial_mappings = nquirks = nentries = nitems = nops = nmacros = nexpressions = 0;
    return true;
}

void config_builder_t::finish() {
    if (!fill) {
        return;
    }
    fill = false;
    my_mutex_exit(MutexId::QUIRKS);
    my_mutex_exit(MutexId::EXPRESSIONS);
    my_mutex_exit(MutexId::MACROS);
}

void config_builder_t::add_mapping(const mapping_config_t& mapping) {
    if (fill) {
        config_mappings.first[config_mappings.n++] = mapping;
    }
    nmappings++;
    nspecial_mappings += is_special(mapping);
    if (nmappings > CONFIG_UNITS) {
        over = true;
    }
}

void config_builder_t::add_quirk(const tlc_quirk_t& quirk) {
    if (nquirks >= MAX_QUIRKS) {
        over = true;
        return;
    }
    if (fill) {
        quirk_storage[quirks.n++] = quirk;
    }
    nquirks++;
}

void config_builder_t::set_custom_descriptor(const uint8_t* data, uint16_t len) {
    if (len > CUSTOM_DESCRIPTOR_MAX_SIZE) {
        over = true;
        return;
    }
    if (fill) {
        memcpy(custom_descriptor.bytes, data, len);
        custom_descriptor.n = len;
    }
}

void config_builder_t::start_macro() {
    macro_first_entry = nentries;
}

void config_builder_t::start_macro_entry() {
    if (nentries == 0xFFFF) {
        over = true;
        return;
    }
    if (fill) {
        config_macro_entries[nentries] = { .first_item = nitems, .nitems = 0 };
    }
    nentries++;
}

void config_builder_t::add_macro_item(const macro_usage_t& item) {
    if ((nitems == 0xFFFF) || (nentries == macro_first_entry)) {
        over = true;
        return;
    }
    if (fill) {
        config_macro_items[nitems] = item;
        config_macro_entries[nentries - 1].nitems++;
    }
    nitems++;
}

void config_builder_t::end_macro(uint16_t index, uint16_t entry_duration, bool repeating) {
    if (index >= MAX_MACROS) {
        over = true;
        return;
    }
    if (fill) {
        macro_t& macro = macros.items[index];
        macro.entries = { .first = macro_first_entry, .n = (uint16_t) (nentries - macro_first_entry) };
        macro.entry_duration = entry_duration;
        macro.repeating = repeating;
        macro.valid = true;
        macros.n = std::max<uint16_t>(macros.n, index + 1);
    }
}

void config_builder_t::start_expression() {
    expression_first_op = nops;
}

void config_builder_t::add_expr_op(const expr_elem_t& op) {
    if (nops == 0xFFFF) {
        over = true;
        return;
    }
    if (fill) {
        config_expr_ops[nops] = op;
    }
    nops++;
}

void config_builder_t::end_expression(uint16_t index) {
    if (index >= MAX_EXPRESSIONS) {
        over = true;
        return;
    }
    if (fill) {
        expressions.items[index] = { .first = expression_first_op, .n = (uint16_t) (nops - expression_first_op) };
        expressions.n = std::max<uint16_t>(expressions.n, index + 1);
    }
}

void config_drop_empty() {
    my_mutex_enter(MutexId::MACROS);
    while ((macros.n > 0) && macros.items[macros.n - 1].empty()) {
        macros.n--;
    }
    my_mutex_exit(MutexId::MACROS);
    my_mutex_enter(MutexId::EXPRESSIONS);
    while ((expressions.n > 0) && (expressions.items[expressions.n - 1].n == 0)) {
        expressions.n--;
    }
    my_mutex_exit(MutexId::EXPRESSIONS);
}
