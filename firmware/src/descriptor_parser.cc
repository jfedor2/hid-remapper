#include <algorithm>
#include <cstring>
#include <vector>

#include "descriptor_parser.h"
#include "device_inputs.h"
#include "message_log.h"
#include "globals.h"
#include "platform.h"
#include "quirks.h"
#include "remapper.h"

const uint8_t HID_INPUT = 0x80;
const uint8_t HID_OUTPUT = 0x90;
const uint8_t HID_FEATURE = 0xB0;
const uint8_t HID_COLLECTION = 0xA0;
const uint8_t HID_END_COLLECTION = 0xC0;
const uint8_t HID_USAGE_PAGE = 0x04;
const uint8_t HID_REPORT_SIZE = 0x74;
const uint8_t HID_REPORT_ID = 0x84;
const uint8_t HID_REPORT_COUNT = 0x94;
const uint8_t HID_USAGE = 0x08;
const uint8_t HID_USAGE_MINIMUM = 0x18;
const uint8_t HID_USAGE_MAXIMUM = 0x28;
const uint8_t HID_LOGICAL_MINIMUM = 0x14;
const uint8_t HID_LOGICAL_MAXIMUM = 0x24;
const uint8_t HID_PUSH = 0xA4;
const uint8_t HID_POP = 0xB4;

static void pack_entry(packed_input_t& item, uint32_t usage, uint8_t report_id, const usage_def_t& usage_def) {
    item = pack_input(usage, report_id, usage_def);
}

static void pack_entry(device_output_t& item, uint32_t usage, uint8_t report_id, const usage_def_t& usage_def) {
    item = (device_output_t){
        .usage = usage,
        .bitpos = usage_def.bitpos,
        .size = usage_def.size,
        .report_id = report_id,
        .tlc = usage_def.tlc,
    };
}

// If a usage is in a report more than once, the first one wins.
template <typename T>
static void add_usage(usage_list_t<T>* list, uint32_t usage, uint8_t report_id, const usage_def_t& usage_def) {
    if ((list == NULL) || (list->find(report_id, usage) != NULL)) {
        return;
    }
    T* item = list->add(report_id, usage);
    if (item != NULL) {
        pack_entry(*item, usage, report_id, usage_def);
    }
}

interface_info_t interfaces[MAX_INTERFACES];
bool our_out_has_report_id = false;

// Each interface's outputs together, sorted by usage; the output reports in the order they
// were added, their buffers in the same order. Removing an interface's closes the gap.
static device_output_t device_output_pool[DEVICE_OUTPUTS_MAX];
static uint16_t device_outputs_in_use = 0;
out_report_t out_reports[OUT_REPORTS_MAX];
uint8_t nout_reports = 0;
static uint8_t out_report_buffers[2][OUT_REPORT_BYTES_MAX];  // to send, sent last
static uint16_t out_report_bytes_in_use = 0;
bool device_outputs_moved = false;

device_outputs_t device_outputs(const interface_info_t& info) {
    return { device_output_pool + info.first_output, device_output_pool + info.first_output + info.noutputs };
}

const out_report_t* find_out_report(uint16_t interface, uint8_t report_id) {
    for (uint8_t i = 0; i < nout_reports; i++) {
        if ((out_reports[i].interface == interface) && (out_reports[i].report_id == report_id)) {
            return &out_reports[i];
        }
    }
    return NULL;
}

uint8_t* out_report_data(const out_report_t& report) {
    return out_report_buffers[0] + report.offset;
}

uint8_t* out_report_prev(const out_report_t& report) {
    return out_report_buffers[1] + report.offset;
}

static void device_outputs_erase(interface_info_t& info) {
    if (info.noutputs > 0) {
        uint16_t first = info.first_output;
        uint16_t count = info.noutputs;
        memmove(device_output_pool + first, device_output_pool + first + count, (device_outputs_in_use - first - count) * sizeof(device_output_t));
        device_outputs_in_use -= count;
        for (auto& other : interfaces) {
            if (other.used && (other.first_output > first)) {
                other.first_output -= count;
            }
        }
        info.noutputs = 0;
        device_outputs_moved = true;
    }
    uint8_t kept = 0;
    uint16_t offset = 0;
    for (uint8_t i = 0; i < nout_reports; i++) {
        out_report_t report = out_reports[i];
        if (report.interface == info.interface) {
            device_outputs_moved = true;
            continue;
        }
        for (auto& buffer : out_report_buffers) {
            memmove(buffer + offset, buffer + report.offset, report.size);
        }
        report.offset = offset;
        offset += report.size;
        out_reports[kept++] = report;
    }
    nout_reports = kept;
    out_report_bytes_in_use = offset;
}

static parsed_outputs_t device_outputs_start(interface_info_t& info) {
    device_outputs_erase(info);
    return { .items = device_output_pool + device_outputs_in_use, .n = 0, .room = (uint16_t) (DEVICE_OUTPUTS_MAX - device_outputs_in_use), .dropped = 0 };
}

// The outputs, and the output reports parse_descriptor() found. Returns how many reports
// didn't fit.
static uint32_t device_outputs_commit(interface_info_t& info, parsed_outputs_t& outputs) {
    uint32_t dropped = 0;
    info.first_output = device_outputs_in_use;
    info.noutputs = outputs.n;
    device_outputs_in_use += outputs.n;
    std::sort(outputs.begin(), outputs.end(), [](const device_output_t& a, const device_output_t& b) {
        return (a.usage != b.usage) ? (a.usage < b.usage) : (a.report_id < b.report_id);
    });
    uint8_t first_report = nout_reports;
    uint16_t first_byte = out_report_bytes_in_use;
    for (uint16_t i = 0; i < nparsed_reports; i++) {
        if (parsed_reports[i].type != ReportType::OUTPUT) {
            continue;
        }
        uint8_t report_id = parsed_reports[i].report_id;
        uint16_t size = parsed_reports[i].bits / 8;
        if ((size > 255) || (nout_reports >= OUT_REPORTS_MAX) || (out_report_bytes_in_use + size > OUT_REPORT_BYTES_MAX)) {
            dropped++;
            continue;
        }
        out_reports[nout_reports++] = { .interface = info.interface, .offset = out_report_bytes_in_use, .report_id = report_id, .size = (uint8_t) size };
        for (auto& buffer : out_report_buffers) {
            memset(buffer + out_report_bytes_in_use, 0, size);
        }
        out_report_bytes_in_use += size;
    }
    std::sort(out_reports + first_report, out_reports + nout_reports, [](const out_report_t& a, const out_report_t& b) { return a.report_id < b.report_id; });
    // the buffers are all zeros, so they don't have to move with the reports
    uint16_t offset = first_byte;
    for (uint8_t i = first_report; i < nout_reports; i++) {
        out_reports[i].offset = offset;
        offset += out_reports[i].size;
    }
    if ((info.noutputs > 0) || (nout_reports > first_report)) {
        device_outputs_moved = true;
    }
    return dropped;
}

interface_info_t* find_interface(uint16_t interface) {
    for (auto& info : interfaces) {
        if (info.used && (info.interface == interface)) {
            return &info;
        }
    }
    return NULL;
}

interface_info_t* add_interface(uint16_t interface) {
    interface_info_t* found = find_interface(interface);
    if (found != NULL) {
        return found;
    }
    for (auto& info : interfaces) {
        if (!info.used) {
            info = { .interface = interface, .port = 0, .used = true, .has_report_id = false };
            return &info;
        }
    }
    log_message(LogType::GENERAL, "Too many interfaces, %04x ignored", interface);
    return NULL;
}

static void add_synthetic_dpad_usages(parsed_inputs_t& inputs) {
    static const uint32_t directions[] = { DPAD_USAGE_LEFT, DPAD_USAGE_RIGHT, DPAD_USAGE_UP, DPAD_USAGE_DOWN };
    // Most gamepads use 0-7 for dpad, Xbox controllers over Bluetooth use 1-8
    static const uint16_t masks[2][4] = {
        { 0b11100000, 0b00001110, 0b10000011, 0b00111000 },
        { 0b111000000, 0b000011100, 0b100000110, 0b001110000 },
    };
    uint16_t n = inputs.n;
    for (uint16_t i = 0; i < n; i++) {
        if (inputs.items[i].usage != DPAD_USAGE) {
            continue;
        }
        usage_def_t dpad_usage_def = unpack_input(inputs.items[i]);
        uint8_t report_id = inputs.items[i].report_id;
        if ((dpad_usage_def.logical_minimum != 0) && (dpad_usage_def.logical_minimum != 1)) {
            continue;
        }
        dpad_usage_def.tlc = REMAPPER_TLC;
        dpad_usage_def.is_array = true;
        dpad_usage_def.count = 1;
        for (int j = 0; j < 4; j++) {
            dpad_usage_def.index_mask = masks[dpad_usage_def.logical_minimum][j];
            packed_input_t* direction = inputs.get(report_id, directions[j]);
            if (direction != NULL) {
                *direction = pack_input(directions[j], report_id, dpad_usage_def);
            }
        }
    }
    // Quirks (and the descriptors we make up for Xbox controllers) have D-pad
    // directions of their own.
    for (auto& input : inputs) {
        if ((input.usage & 0xFFFF0000) == DPAD_USAGE_PAGE) {
            input.tlc = REMAPPER_TLC;
        }
    }
}

static packed_input_t device_input_pool[DEVICE_INPUTS_MAX];
static uint16_t device_inputs_in_use = 0;
// in no particular order
static device_interface_t device_interface_list[33];  // interface_index() has room for 32, and OUR_OUT_INTERFACE
static uint8_t ndevice_interfaces = 0;

usage_def_t unpack_input(const packed_input_t& input) {
    return (usage_def_t){
        .report_id = input.report_id,
        .size = input.size,
        .bitpos = input.bitpos,
        .is_relative = (input.flags & DEVICE_INPUT_RELATIVE) != 0,
        .is_array = (input.flags & DEVICE_INPUT_ARRAY) != 0,
        .tlc = input.tlc,
        .logical_minimum = input.logical_minimum,
        .logical_maximum = input.logical_maximum,
        .index = (input.flags & DEVICE_INPUT_INDEX_MASK) ? 0 : input.index,
        .count = input.count,
        .usage_maximum = input.range ? input.usage + input.range - 1 : 0,
        .index_mask = (uint16_t) ((input.flags & DEVICE_INPUT_INDEX_MASK) ? input.index : 0),
    };
}

static device_interface_t* find_device_interface(uint16_t interface) {
    for (uint8_t i = 0; i < ndevice_interfaces; i++) {
        if (device_interface_list[i].interface == interface) {
            return &device_interface_list[i];
        }
    }
    return nullptr;
}

device_inputs_t device_inputs(uint16_t interface) {
    device_interface_t* itf = find_device_interface(interface);
    if (itf == nullptr) {
        return { device_input_pool, device_input_pool };
    }
    return { device_input_pool + itf->first, device_input_pool + itf->first + itf->count };
}

device_inputs_t device_inputs(uint16_t interface, uint8_t report_id) {
    device_inputs_t all = device_inputs(interface);
    auto first = std::lower_bound(all.first, all.last, report_id, [](const packed_input_t& a, uint8_t id) { return a.report_id < id; });
    auto last = std::upper_bound(first, all.last, report_id, [](uint8_t id, const packed_input_t& a) { return id < a.report_id; });
    return { first, last };
}

const device_interface_t* device_interfaces_begin() {
    return device_interface_list;
}

const device_interface_t* device_interfaces_end() {
    return device_interface_list + ndevice_interfaces;
}

uint16_t device_inputs_used() {
    return device_inputs_in_use;
}

void device_inputs_erase(uint16_t interface) {
    device_interface_t* itf = find_device_interface(interface);
    if (itf == nullptr) {
        return;
    }
    uint16_t first = itf->first;
    uint16_t count = itf->count;
    memmove(device_input_pool + first, device_input_pool + first + count, (device_inputs_in_use - first - count) * sizeof(packed_input_t));
    device_inputs_in_use -= count;
    for (uint8_t i = 0; i < ndevice_interfaces; i++) {
        if (device_interface_list[i].first > first) {
            device_interface_list[i].first -= count;
        }
    }
    *itf = device_interface_list[--ndevice_interfaces];
}

packed_input_t pack_input(uint32_t usage, uint8_t report_id, const usage_def_t& usage_def) {
    uint32_t range = 0;
    if (usage_def.usage_maximum != 0) {
        range = std::min<uint32_t>(usage_def.usage_maximum - usage + 1, 0xFFFF);
    }
    bool masked = usage_def.index_mask != 0;
    return (packed_input_t){
        .usage = usage,
        .logical_minimum = usage_def.logical_minimum,
        .logical_maximum = usage_def.logical_maximum,
        .index = masked ? usage_def.index_mask : usage_def.index,
        .bitpos = usage_def.bitpos,
        .count = (uint16_t) std::min<uint32_t>(usage_def.count, 0xFFFF),
        .range = (uint16_t) range,
        .size = usage_def.size,
        .report_id = report_id,
        .tlc = usage_def.tlc,
        .flags = (uint8_t) ((usage_def.is_relative ? DEVICE_INPUT_RELATIVE : 0) |
                            (usage_def.is_array ? DEVICE_INPUT_ARRAY : 0) |
                            (masked ? DEVICE_INPUT_INDEX_MASK : 0)),
    };
}

parsed_inputs_t device_inputs_start(uint16_t interface) {
    device_inputs_erase(interface);
    uint16_t room = DEVICE_INPUTS_MAX - device_inputs_in_use;
    if (ndevice_interfaces >= sizeof(device_interface_list) / sizeof(device_interface_list[0])) {
        room = 0;
    }
    return { .items = device_input_pool + device_inputs_in_use, .n = 0, .room = room, .dropped = 0 };
}

void device_inputs_commit(uint16_t interface, parsed_inputs_t& inputs) {
    std::sort(inputs.begin(), inputs.end(), [](const packed_input_t& a, const packed_input_t& b) {
        return (a.report_id != b.report_id) ? (a.report_id < b.report_id) : (a.usage < b.usage);
    });
    if (inputs.n > 0) {
        device_interface_list[ndevice_interfaces++] = { .interface = interface, .first = device_inputs_in_use, .count = inputs.n };
        device_inputs_in_use += inputs.n;
    }
}

void parse_descriptor(uint16_t vendor_id, uint16_t product_id, const uint8_t* report_descriptor, int len, uint16_t interface, uint8_t itf_num) {
    my_mutex_enter(MutexId::THEIR_USAGES);
    interface_info_t* info = add_interface(interface);
    if (info == NULL) {
        my_mutex_exit(MutexId::THEIR_USAGES);
        return;
    }
    parsed_inputs_t inputs = device_inputs_start(interface);
    parsed_outputs_t outputs = device_outputs_start(*info);
    uint32_t feature_report_ids[8] = {};
    parse_descriptor(&inputs, &outputs, feature_report_ids, info->has_report_id, report_descriptor, len);
    auto has_feature = [&feature_report_ids](uint8_t report_id) { return (feature_report_ids[report_id / 32] >> (report_id % 32)) & 1; };
    info->ps_auth_reports = has_feature(0x03) && has_feature(0xF0) && has_feature(0xF1) && has_feature(0xF2) && has_feature(0xF3);
    apply_quirks(vendor_id, product_id, inputs, report_descriptor, len, itf_num);
    add_synthetic_dpad_usages(inputs);
    device_inputs_commit(interface, inputs);
    if (inputs.dropped > 0) {
        log_message(LogType::GENERAL, "Too many inputs, %lu of %04x:%04x's ignored", (unsigned long) inputs.dropped, vendor_id, product_id);
    }
    uint32_t dropped = outputs.dropped + device_outputs_commit(*info, outputs);
    if (dropped > 0) {
        log_message(LogType::GENERAL, "Too many outputs, %lu of %04x:%04x's ignored", (unsigned long) dropped, vendor_id, product_id);
    }

    my_mutex_exit(MutexId::THEIR_USAGES);
    their_descriptor_updated = true;
}

static ReportType item_to_report_type(uint8_t item) {
    switch (item) {
        default:
        case HID_INPUT:
            return ReportType::INPUT;
        case HID_OUTPUT:
            return ReportType::OUTPUT;
        case HID_FEATURE:
            return ReportType::FEATURE;
    }
}

// Global items, saved and restored by Push and Pop.
struct global_state_t {
    uint32_t usage_page = 0;
    uint32_t report_size = 0;
    uint32_t report_count = 0;
    uint8_t report_id = 0;
    int32_t logical_minimum = 0;
    int32_t logical_maximum = 0;
    int32_t unsigned_logical_maximum = 0;
};

// Like Linux, a 1- or 2-byte usage is combined with a Usage Page when it's
// read, and then again with the page in effect at the main item, unless a
// usage after it already has that page. So "Usage, Usage Page, Input" puts
// the usage on the later page (as the spec says), while "Usage Page A,
// Usage, Usage Page B, Usage, Input" keeps the first usage on page A
// (where the spec, and Windows, would move it to page B).
struct local_usage_t {
    uint32_t usage;
    bool extended;  // 4-byte usage with its own page
};

// The usages since the last main item, in order. Real descriptors have up to a few
// dozen; the rest are ignored.
#ifndef LOCAL_USAGES_MAX
#define LOCAL_USAGES_MAX 128
#endif
struct local_usages_t {
    uint32_t usages[LOCAL_USAGES_MAX];
    uint32_t extended[(LOCAL_USAGES_MAX + 31) / 32];
    uint16_t first;
    uint16_t last;  // one past
    bool overflow;

    bool empty() const { return first == last; }
    void clear() { first = last = 0; }
    local_usage_t at(uint16_t i) const { return { usages[i], ((extended[i / 32] >> (i % 32)) & 1) != 0 }; }
    void set(uint16_t i, local_usage_t usage) {
        usages[i] = usage.usage;
        extended[i / 32] = (extended[i / 32] & ~(1u << (i % 32))) | ((uint32_t) usage.extended << (i % 32));
    }
    void push_back(local_usage_t usage) {
        if (last >= LOCAL_USAGES_MAX) {
            overflow = true;
            return;
        }
        set(last++, usage);
    }
    local_usage_t front() const { return at(first); }
    void pop_front() { first++; }
};

// The parser's working state is static to keep it off the stack; everything that
// parses holds THEIR_USAGES.
static local_usages_t local_usages;
parsed_report_t parsed_reports[PARSED_REPORTS_MAX];
uint16_t nparsed_reports = 0;
static bool parsed_reports_overflow;

// The bit position so far in this report, or NULL if there are too many.
static uint16_t* report_bits(ReportType type, uint8_t report_id) {
    for (uint16_t i = 0; i < nparsed_reports; i++) {
        if ((parsed_reports[i].type == type) && (parsed_reports[i].report_id == report_id)) {
            return &parsed_reports[i].bits;
        }
    }
    if (nparsed_reports >= PARSED_REPORTS_MAX) {
        parsed_reports_overflow = true;
        return NULL;
    }
    parsed_reports[nparsed_reports] = { .type = type, .report_id = report_id, .bits = 0 };
    return &parsed_reports[nparsed_reports++].bits;
}

static int32_t sign_extend(uint32_t value, uint8_t item_size) {
    if (item_size == 0) {
        return 0;
    }
    if (item_size >= 4) {
        return (int32_t) value;
    }
    uint32_t sign_bit = 1u << (item_size * 8 - 1);
    if (value & sign_bit) {
        value |= ~((sign_bit << 1) - 1);
    }
    return (int32_t) value;
}

static void rebind_usage_page(local_usage_t& usage, uint32_t usage_page) {
    usage.usage = (usage_page << 16) | (usage.usage & 0xFFFF);
}

static void apply_last_usage_page(local_usages_t& usages, local_usage_t& usage_minimum, local_usage_t& usage_maximum, uint32_t usage_page) {
    for (uint16_t i = usages.last; i > usages.first; i--) {
        local_usage_t usage = usages.at(i - 1);
        if (usage.extended) {
            continue;
        }
        if ((usage.usage >> 16) == usage_page) {
            break;
        }
        rebind_usage_page(usage, usage_page);
        usages.set(i - 1, usage);
    }
    if (!usage_minimum.extended) {
        rebind_usage_page(usage_minimum, usage_page);
    }
    if (!usage_maximum.extended) {
        rebind_usage_page(usage_maximum, usage_page);
    }
}

#define GLOBAL_STACK_SIZE 4

template <typename OUT>
void parse_descriptor(
    parsed_inputs_t* inputs,
    usage_list_t<OUT>* outputs,
    uint32_t* feature_report_ids,
    bool& has_report_id,
    const uint8_t* report_descriptor,
    int len) {
    int idx = 0;

    nparsed_reports = 0;
    parsed_reports_overflow = false;
    global_state_t g;
    global_state_t global_stack[GLOBAL_STACK_SIZE];
    int global_stack_depth = 0;
    local_usages_t& usages = local_usages;
    usages.clear();
    usages.overflow = false;
    local_usage_t usage_minimum = { 0, false };
    local_usage_t usage_maximum = { 0, false };
    bool have_usage_minimum = false;
    bool have_usage_maximum = false;
    uint32_t collection_depth = 0;
    uint8_t tlc = 0;  // the top-level collection we're in

    auto mark_usage = [&](
                          ReportType report_type,
                          uint32_t usage,
                          uint8_t report_id,
                          uint16_t bitpos,
                          uint8_t size,
                          bool is_relative,
                          int32_t logical_minimum,
                          int32_t logical_maximum,
                          bool is_array,
                          uint32_t index,
                          uint32_t count,
                          uint32_t usage_maximum,
                          uint8_t tlc) {
        if (bitpos >= (8 * ((report_id == 0) ? 64 : 63))) {
            // We don't currently handle reports longer than 64 bytes so let's save some memory.
            // It's probably a broken descriptor anyway.
            return;
        }
        usage_def_t usage_def = {
            .report_id = report_id,
            .size = size,
            .bitpos = bitpos,
            .is_relative = is_relative,
            .is_array = is_array,
            .tlc = tlc,
            .logical_minimum = logical_minimum,
            .logical_maximum = logical_maximum,
            .index = index,
            .count = count,
            .usage_maximum = usage_maximum,
        };
        switch (report_type) {
            case ReportType::INPUT:
                add_usage(inputs, usage, report_id, usage_def);
                break;
            case ReportType::OUTPUT:
                add_usage(outputs, usage, report_id, usage_def);
                break;
            case ReportType::FEATURE:
                if (feature_report_ids != NULL) {
                    feature_report_ids[report_id / 32] |= 1u << (report_id % 32);
                }
                break;
        }
    };

    auto clear_local_items = [&]() {
        usages.clear();
        usage_minimum = { 0, false };
        usage_maximum = { 0, false };
        have_usage_minimum = false;
        have_usage_maximum = false;
    };

    // a usage, as read: combined with the current page unless it's extended
    auto full_usage = [&g](uint32_t value, uint8_t item_size) -> local_usage_t {
        if (item_size <= 2) {
            return { (g.usage_page << 16) | value, false };
        }
        return { value, true };
    };

    while (idx < len) {
        if (report_descriptor[idx] == 0 && idx == len - 1) {
            break;  // trailing padding byte
        }

        if (report_descriptor[idx] == 0xFE) {  // long item: skip it
            if (idx + 2 >= len) {
                break;
            }
            idx += 3 + report_descriptor[idx + 1];
            continue;
        }

        uint8_t item = report_descriptor[idx] & 0xFC;
        uint8_t item_size = report_descriptor[idx] & 0x03;
        if (item_size == 3) {
            item_size = 4;
        }
        if (idx + 1 + item_size > len) {
            break;  // truncated item
        }
        uint32_t value = 0;
        idx++;
        for (int i = 0; i < item_size; i++) {
            value |= report_descriptor[idx++] << (i * 8);
        }

        switch (item) {
            case HID_INPUT:
            case HID_OUTPUT:
            case HID_FEATURE: {
                apply_last_usage_page(usages, usage_minimum, usage_maximum, g.usage_page);
                ReportType report_type = item_to_report_type(item);
                bool relative = value & (1 << 2);
                uint16_t* report_pos = report_bits(report_type, g.report_id);
                if (report_pos == NULL) {
                    clear_local_items();
                    break;
                }
                uint16_t& pos = *report_pos;
                // past this, mark_usage() ignores fields (see there)
                uint32_t max_bitpos = 8 * ((g.report_id == 0) ? 64 : 63);
                if (g.report_size == 0) {
                    // Fields of no size: nothing to read, and the loops below
                    // rely on every field moving the bit position forward.
                } else if ((value & 0x03) == 0x02) {  // scalar
                    if (have_usage_minimum && have_usage_maximum && usage_minimum.usage && usage_maximum.usage) {
                        uint32_t usage = usage_minimum.usage;
                        for (uint32_t i = 0; i < g.report_count; i++) {
                            if (pos >= max_bitpos) {
                                // nothing more to mark, just account for the rest of the fields
                                pos += (uint16_t) (g.report_size * (g.report_count - i));
                                break;
                            }
                            mark_usage(
                                report_type,
                                usage,
                                g.report_id,
                                pos,
                                g.report_size,
                                relative,
                                g.logical_minimum,
                                g.logical_maximum,
                                false,
                                0,
                                0,
                                0,
                                tlc);

                            if (usage < usage_maximum.usage) {
                                usage++;
                            }

                            pos += g.report_size;
                        }
                    } else if (!usages.empty()) {
                        uint32_t usage = 0;
                        for (uint32_t i = 0; i < g.report_count; i++) {
                            if (pos >= max_bitpos) {
                                pos += (uint16_t) (g.report_size * (g.report_count - i));
                                break;
                            }
                            if (!usages.empty()) {
                                usage = usages.front().usage;
                                usages.pop_front();
                            }

                            mark_usage(
                                report_type,
                                usage,
                                g.report_id,
                                pos,
                                g.report_size,
                                relative,
                                g.logical_minimum,
                                g.logical_maximum,
                                false,
                                0,
                                0,
                                0,
                                tlc);

                            pos += g.report_size;
                        }
                    } else {
                        pos += g.report_size * g.report_count;
                    }
                } else if ((value & 0x03) == 0x00) {  // array
                    if (have_usage_minimum && have_usage_maximum && usage_minimum.usage && usage_maximum.usage) {
                        uint32_t effective_usage_maximum =
                            std::min(usage_maximum.usage, usage_minimum.usage + g.unsigned_logical_maximum - g.logical_minimum);

                        mark_usage(
                            report_type,
                            usage_minimum.usage,
                            g.report_id,
                            pos,
                            g.report_size,
                            relative,
                            g.logical_minimum,
                            g.unsigned_logical_maximum,
                            true,
                            g.logical_minimum,
                            g.report_count,
                            effective_usage_maximum,
                            tlc);
                    } else if (!usages.empty()) {
                        // Indexes past the end of the usage list don't map to
                        // anything new, so stop there (the logical range can be huge).
                        for (int index = g.logical_minimum; (index <= g.unsigned_logical_maximum) && !usages.empty(); index++) {
                            uint32_t usage = usages.front().usage;
                            usages.pop_front();

                            mark_usage(
                                report_type,
                                usage,
                                g.report_id,
                                pos,
                                g.report_size,
                                relative,
                                g.logical_minimum,
                                g.unsigned_logical_maximum,
                                true,
                                index,
                                g.report_count,
                                0,
                                tlc);
                        }
                    }
                    pos += g.report_size * g.report_count;
                } else {  // constant
                    pos += g.report_size * g.report_count;
                }

                clear_local_items();
                break;
            }
            case HID_COLLECTION:
                apply_last_usage_page(usages, usage_minimum, usage_maximum, g.usage_page);
                if (collection_depth == 0) {
                    tlc = usages.empty() ? 0 : intern_tlc(usages.front().usage);
                }
                collection_depth++;
                clear_local_items();
                break;
            case HID_END_COLLECTION:
                if (collection_depth > 0) {
                    collection_depth--;
                    if (collection_depth == 0) {
                        tlc = 0;
                    }
                }
                clear_local_items();
                break;
            case HID_USAGE_PAGE:
                g.usage_page = value & 0xFFFF;
                break;
            case HID_REPORT_SIZE:
                g.report_size = value;
                break;
            case HID_REPORT_ID:
                g.report_id = value;
                has_report_id = true;
                break;
            case HID_REPORT_COUNT:
                g.report_count = value;
                break;
            case HID_LOGICAL_MINIMUM:
                g.logical_minimum = sign_extend(value, item_size);
                break;
            case HID_LOGICAL_MAXIMUM:
                g.logical_maximum = sign_extend(value, item_size);
                // Arrays use this one: Logical Maximum (255) is sometimes
                // encoded as 25 FF, which is really -1.
                // XXX for 32-bit items it can still be negative
                g.unsigned_logical_maximum = value;
                break;
            case HID_PUSH:
                // too deep: ignored, like a Push/Pop we don't support
                if (global_stack_depth < GLOBAL_STACK_SIZE) {
                    global_stack[global_stack_depth++] = g;
                }
                break;
            case HID_POP:
                if (global_stack_depth > 0) {
                    g = global_stack[--global_stack_depth];
                }
                break;
            case HID_USAGE:
                // Delimiters are ignored, like Linux and macOS do: the
                // alternatives in a delimiter set go to separate fields.
                usages.push_back(full_usage(value, item_size));
                break;
            case HID_USAGE_MINIMUM:
                usage_minimum = full_usage(value, item_size);
                have_usage_minimum = true;
                break;
            case HID_USAGE_MAXIMUM:
                usage_maximum = full_usage(value, item_size);
                have_usage_maximum = true;
                break;
        }
    }

    if (usages.overflow || parsed_reports_overflow) {
        log_message(LogType::GENERAL, "Too many %s in a descriptor, some ignored", usages.overflow ? "usages in a row" : "reports");
    }
}

template void parse_descriptor(parsed_inputs_t*, parsed_inputs_t*, uint32_t*, bool&, const uint8_t*, int);
template void parse_descriptor(parsed_inputs_t*, parsed_outputs_t*, uint32_t*, bool&, const uint8_t*, int);

// A user-defined descriptor for our side: walk it cheaply first, so that the
// parser and the code using its output don't get fed something that makes
// them loop for a very long time or that doesn't fit our buffers.
bool validate_custom_descriptor(const uint8_t* descriptor, int len) {
    const uint32_t MAX_REPORT_SIZE_BITS = 32;
    const uint32_t MAX_REPORT_COUNT = 1024;
    const uint32_t MAX_USAGE_RANGE = 4096;
    // Every field with a usage becomes an entry in our inputs (OUR_INPUTS_MAX).
    // Real descriptors have up to ~160 (our own mouse and keyboard descriptor
    // 153), but within the other limits one could have tens of thousands and
    // take a long time to parse.
    const uint32_t MAX_USAGE_FIELDS = 512;
    uint32_t usage_fields = 0;
    uint32_t usage_count = 0;  // Usage items since the last main item

    uint32_t report_size = 0;
    uint32_t report_count = 0;
    uint32_t usage_page = 0;
    uint8_t report_id = 0;
    // Push/Pop, as in parse_descriptor(): otherwise a Pop could bring back
    // a Report Count or Size we never checked against the report's length
    struct pushed_t {
        uint32_t report_size, report_count, usage_page;
        uint8_t report_id;
    };
    pushed_t stack[GLOBAL_STACK_SIZE];
    int stack_depth = 0;
    uint32_t usage_minimum = 0;
    uint32_t usage_maximum = 0;
    bool have_usage_minimum = false;
    bool have_usage_maximum = false;
    bool any_report_id = false;
    bool main_item_before_report_id = false;
    bool any_input = false;
    // input report ID -> bits so far, only for the IDs used (usually a few)
    std::vector<std::pair<uint8_t, uint32_t>> input_bits;

    int idx = 0;
    while (idx < len) {
        if ((descriptor[idx] == 0) && (idx == len - 1)) {
            break;  // trailing padding byte
        }
        if (descriptor[idx] == 0xFE) {
            return false;  // long items aren't supported
        }
        uint8_t item = descriptor[idx] & 0xFC;
        uint8_t item_size = descriptor[idx] & 0x03;
        if (item_size == 3) {
            item_size = 4;
        }
        if (idx + 1 + item_size > len) {
            return false;
        }
        uint32_t value = 0;
        for (int i = 0; i < item_size; i++) {
            value |= descriptor[idx + 1 + i] << (i * 8);
        }
        idx += 1 + item_size;

        switch (item) {
            case HID_INPUT:
            case HID_OUTPUT:
            case HID_FEATURE:
                if (have_usage_minimum && have_usage_maximum &&
                    ((usage_maximum < usage_minimum) || (usage_maximum - usage_minimum >= MAX_USAGE_RANGE))) {
                    return false;
                }
                if (!any_report_id) {
                    main_item_before_report_id = true;
                }
                if (!(value & 0x01)) {  // data, not constant: an upper bound on the parser's entries
                    bool range = have_usage_minimum && have_usage_maximum;
                    uint32_t usages = range ? (usage_maximum - usage_minimum + 1) : usage_count;
                    if (value & 0x02) {  // variable
                        usage_fields += std::min(report_count, usages);
                    } else {  // array: a usage range is one entry
                        usage_fields += range ? 1 : usage_count;
                    }
                    if (usage_fields > MAX_USAGE_FIELDS) {
                        return false;
                    }
                }
                if (item == HID_INPUT) {
                    any_input = true;
                    auto it = std::find_if(input_bits.begin(), input_bits.end(), [report_id](auto const& x) { return x.first == report_id; });
                    if (it == input_bits.end()) {
                        input_bits.push_back({ report_id, 0 });
                        it = input_bits.end() - 1;
                    }
                    it->second += report_size * report_count;
                    // with a report ID, the ID takes one of the 64 bytes
                    if (it->second > (uint32_t) ((report_id != 0) ? 63 : 64) * 8) {
                        return false;
                    }
                }
                have_usage_minimum = false;
                have_usage_maximum = false;
                usage_count = 0;
                break;
            case HID_COLLECTION:
            case HID_END_COLLECTION:
                have_usage_minimum = false;
                have_usage_maximum = false;
                usage_count = 0;
                break;
            case HID_USAGE:
                usage_count++;
                break;
            case HID_USAGE_PAGE:
                usage_page = value & 0xFFFF;
                break;
            case HID_PUSH:
                if (stack_depth < GLOBAL_STACK_SIZE) {
                    stack[stack_depth++] = { report_size, report_count, usage_page, report_id };
                }
                break;
            case HID_POP:
                if (stack_depth > 0) {
                    stack_depth--;
                    report_size = stack[stack_depth].report_size;
                    report_count = stack[stack_depth].report_count;
                    usage_page = stack[stack_depth].usage_page;
                    report_id = stack[stack_depth].report_id;
                }
                break;
            case HID_REPORT_SIZE:
                if (value > MAX_REPORT_SIZE_BITS) {
                    return false;
                }
                report_size = value;
                break;
            case HID_REPORT_COUNT:
                if (value > MAX_REPORT_COUNT) {
                    return false;
                }
                report_count = value;
                break;
            case HID_REPORT_ID:
                if ((value == 0) || (value > 0xFF)) {
                    return false;
                }
                report_id = value;
                any_report_id = true;
                break;
            case HID_USAGE_MINIMUM:
                usage_minimum = (item_size <= 2) ? (usage_page << 16 | value) : value;
                have_usage_minimum = true;
                break;
            case HID_USAGE_MAXIMUM:
                usage_maximum = (item_size <= 2) ? (usage_page << 16 | value) : value;
                have_usage_maximum = true;
                break;
        }
    }

    // Reports either all have IDs or none do.
    if (any_report_id && main_item_before_report_id) {
        return false;
    }

    return any_input;
}

void clear_descriptor_data(uint8_t dev_addr) {
    my_mutex_enter(MutexId::THEIR_USAGES);

    for (auto& info : interfaces) {
        if (info.used && ((info.interface >> 8) == dev_addr)) {
            device_inputs_erase(info.interface);
            device_outputs_erase(info);
            info.used = false;
        }
    }

    my_mutex_exit(MutexId::THEIR_USAGES);
    their_descriptor_updated = true;
}
