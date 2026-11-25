#include <algorithm>
#include <cstring>
#include <deque>
#include <vector>

#include "descriptor_parser.h"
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

void mark_usage(
    std::unordered_map<uint8_t, std::unordered_map<uint32_t, usage_def_t>>* usage_map,
    uint32_t usage,
    uint8_t report_id,
    uint16_t bitpos,
    uint8_t size,
    bool is_relative,
    int32_t logical_minimum,
    int32_t logical_maximum,
    bool is_array = false,
    uint32_t index = 0,
    uint32_t count = 0,
    uint32_t usage_maximum = 0,
    TlcClass tlc_class = TlcClass::UNKNOWN) {
    if (bitpos >= (8 * ((report_id == 0) ? 64 : 63))) {
        // We don't currently handle reports longer than 64 bytes so let's save some memory.
        // It's probably a broken descriptor anyway.
        return;
    }

    (*usage_map)[report_id].try_emplace(usage,
        (usage_def_t){
            .report_id = report_id,
            .size = size,
            .bitpos = bitpos,
            .is_relative = is_relative,
            .is_array = is_array,
            .tlc_class = tlc_class,
            .logical_minimum = logical_minimum,
            .logical_maximum = logical_maximum,
            .index = index,
            .count = count,
            .usage_maximum = usage_maximum,
        });
}

static TlcClass tlc_class_for_usage(uint32_t usage) {
    switch (usage) {
        case 0x00010001:  // Pointer
        case 0x00010002:  // Mouse
            return TlcClass::POINTER;
        case 0x00010004:  // Joystick
        case 0x00010005:  // Game Pad
        case 0x00010008:  // Multi-axis Controller
            return TlcClass::GAMEPAD;
        default:
            return TlcClass::UNKNOWN;
    }
}

void assign_interface_index(uint16_t interface) {
    if (interface_index.count(interface)) {
        return;
    }

    uint8_t i = 0;
    while (i < 31 && ((1 << i) & interface_index_in_use)) {
        i++;
    }

    // if we have more than 32 interfaces, they end up sharing bit 31

    interface_index[interface] = i;
    interface_index_in_use |= 1 << i;
}

static void add_synthetic_dpad_usages(std::unordered_map<uint8_t, std::unordered_map<uint32_t, usage_def_t>>& report_id_usage_map) {
    for (auto& [report_id, usage_map] : report_id_usage_map) {
        auto search = usage_map.find(DPAD_USAGE);
        if (search != usage_map.end()) {
            usage_def_t dpad_usage_def = search->second;
            dpad_usage_def.is_array = true;
            dpad_usage_def.count = 1;

            // Most gamepads use 0-7 for dpad, Xbox controllers over Bluetooth use 1-8
            if (search->second.logical_minimum == 0) {
                dpad_usage_def.index_mask = 0b11100000;
                usage_map[DPAD_USAGE_LEFT] = dpad_usage_def;
                dpad_usage_def.index_mask = 0b00001110;
                usage_map[DPAD_USAGE_RIGHT] = dpad_usage_def;
                dpad_usage_def.index_mask = 0b10000011;
                usage_map[DPAD_USAGE_UP] = dpad_usage_def;
                dpad_usage_def.index_mask = 0b00111000;
                usage_map[DPAD_USAGE_DOWN] = dpad_usage_def;
            } else if (search->second.logical_minimum == 1) {
                dpad_usage_def.index_mask = 0b111000000;
                usage_map[DPAD_USAGE_LEFT] = dpad_usage_def;
                dpad_usage_def.index_mask = 0b000011100;
                usage_map[DPAD_USAGE_RIGHT] = dpad_usage_def;
                dpad_usage_def.index_mask = 0b100000110;
                usage_map[DPAD_USAGE_UP] = dpad_usage_def;
                dpad_usage_def.index_mask = 0b001110000;
                usage_map[DPAD_USAGE_DOWN] = dpad_usage_def;
            }
        }
    }
}

void parse_descriptor(uint16_t vendor_id, uint16_t product_id, const uint8_t* report_descriptor, int len, uint16_t interface, uint8_t itf_num) {
    my_mutex_enter(MutexId::THEIR_USAGES);
    auto their_report_sizes_map = parse_descriptor(
        their_usages[interface],
        their_out_usages[interface],
        their_feature_usages[interface],
        has_report_id_theirs[interface],
        report_descriptor,
        len);
    apply_quirks(vendor_id, product_id, their_usages[interface], report_descriptor, len, itf_num);
    assign_interface_index(interface);
    add_synthetic_dpad_usages(their_usages[interface]);

    for (auto const& [report_id, size] : their_report_sizes_map[ReportType::OUTPUT]) {
        out_report_sizes[(interface << 16) | report_id] = size;
        out_reports[(interface << 16) | report_id] = new uint8_t[size];
        memset(out_reports[(interface << 16) | report_id], 0, size);
        prev_out_reports[(interface << 16) | report_id] = new uint8_t[size];
        memset(prev_out_reports[(interface << 16) | report_id], 0, size);
    }
    for (auto const& [report_id, usage_map] : their_out_usages[interface]) {
        for (auto const& [usage, usage_def] : usage_map) {
            their_out_usages_flat[usage].push_back((interface << 16) | report_id);
        }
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

static void apply_last_usage_page(std::deque<local_usage_t>& usages, local_usage_t& usage_minimum, local_usage_t& usage_maximum, uint32_t usage_page) {
    for (auto it = usages.rbegin(); it != usages.rend(); it++) {
        if (it->extended) {
            continue;
        }
        if ((it->usage >> 16) == usage_page) {
            break;
        }
        rebind_usage_page(*it, usage_page);
    }
    if (!usage_minimum.extended) {
        rebind_usage_page(usage_minimum, usage_page);
    }
    if (!usage_maximum.extended) {
        rebind_usage_page(usage_maximum, usage_page);
    }
}

#define GLOBAL_STACK_SIZE 4

std::unordered_map<ReportType, std::unordered_map<uint8_t, uint16_t>> parse_descriptor(
    std::unordered_map<uint8_t, std::unordered_map<uint32_t, usage_def_t>>& input_usage_map,
    std::unordered_map<uint8_t, std::unordered_map<uint32_t, usage_def_t>>& output_usage_map,
    std::unordered_map<uint8_t, std::unordered_map<uint32_t, usage_def_t>>& feature_usage_map,
    bool& has_report_id,
    const uint8_t* report_descriptor,
    int len) {
    int idx = 0;

    std::unordered_map<ReportType, std::unordered_map<uint8_t, uint16_t>> bitpos;  // in/out/feature -> report_id -> bitpos
    global_state_t g;
    global_state_t global_stack[GLOBAL_STACK_SIZE];
    int global_stack_depth = 0;
    std::deque<local_usage_t> usages;
    local_usage_t usage_minimum = { 0, false };
    local_usage_t usage_maximum = { 0, false };
    bool have_usage_minimum = false;
    bool have_usage_maximum = false;
    uint32_t collection_depth = 0;
    TlcClass tlc_class = TlcClass::UNKNOWN;

    std::unordered_map<ReportType, std::unordered_map<uint8_t, std::unordered_map<uint32_t, usage_def_t>>*> usage_map;
    usage_map[ReportType::INPUT] = &input_usage_map;
    usage_map[ReportType::OUTPUT] = &output_usage_map;
    usage_map[ReportType::FEATURE] = &feature_usage_map;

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
                uint16_t& pos = bitpos[report_type][g.report_id];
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
                                usage_map[report_type],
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
                                tlc_class);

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
                                usage_map[report_type],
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
                                tlc_class);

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
                            usage_map[report_type],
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
                            tlc_class);
                    } else if (!usages.empty()) {
                        // Indexes past the end of the usage list don't map to
                        // anything new, so stop there (the logical range can be huge).
                        for (int index = g.logical_minimum; (index <= g.unsigned_logical_maximum) && !usages.empty(); index++) {
                            uint32_t usage = usages.front().usage;
                            usages.pop_front();

                            mark_usage(
                                usage_map[report_type],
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
                                tlc_class);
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
                    tlc_class = usages.empty() ? TlcClass::UNKNOWN : tlc_class_for_usage(usages.front().usage);
                }
                collection_depth++;
                clear_local_items();
                break;
            case HID_END_COLLECTION:
                if (collection_depth > 0) {
                    collection_depth--;
                    if (collection_depth == 0) {
                        tlc_class = TlcClass::UNKNOWN;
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

    for (auto& [report_type, rep_id_bitpos] : bitpos) {
        for (auto& [report_id_, position] : rep_id_bitpos) {
            position /= 8;  // final bit position becomes report size in bytes
        }
    }

    return bitpos;
}

// A user-defined descriptor for our side: walk it cheaply first, so that the
// parser and the code using its output don't get fed something that makes
// them loop for a very long time or that doesn't fit our buffers.
bool validate_custom_descriptor(const uint8_t* descriptor, int len) {
    const uint32_t MAX_REPORT_SIZE_BITS = 32;
    const uint32_t MAX_REPORT_COUNT = 1024;
    const uint32_t MAX_USAGE_RANGE = 4096;
    // Every field with a usage becomes an entry in the parser's maps (~56
    // bytes each on the device). Real descriptors have up to ~160 (our own
    // mouse and keyboard descriptor 153), but within the other limits one
    // could have tens of thousands and run the device out of memory at boot.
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

    for (auto it = their_usages.cbegin(); it != their_usages.cend();) {
        uint16_t dev_addr_interface = it->first;
        if (dev_addr_interface >> 8 == dev_addr) {
            has_report_id_theirs.erase(dev_addr_interface);

            uint8_t index = interface_index[dev_addr_interface];
            interface_index.erase(dev_addr_interface);
            interface_index_in_use &= ~(1 << index);

            it = their_usages.erase(it);
        } else {
            it++;
        }
    }

    for (auto it = their_feature_usages.cbegin(); it != their_feature_usages.cend();) {
        uint16_t dev_addr_interface = it->first;
        if (dev_addr_interface >> 8 == dev_addr) {
            it = their_feature_usages.erase(it);
        } else {
            it++;
        }
    }

    for (auto it = their_out_usages.cbegin(); it != their_out_usages.cend();) {
        uint16_t dev_addr_interface = it->first;
        if (dev_addr_interface >> 8 == dev_addr) {
            it = their_out_usages.erase(it);
        } else {
            it++;
        }
    }

    for (auto it = out_reports.cbegin(); it != out_reports.cend();) {
        uint32_t dev_addr_int_rep_id = it->first;
        if (dev_addr_int_rep_id >> 24 == dev_addr) {
            out_report_sizes.erase(dev_addr_int_rep_id);
            delete[] prev_out_reports[dev_addr_int_rep_id];
            prev_out_reports.erase(dev_addr_int_rep_id);
            delete[] out_reports[dev_addr_int_rep_id];
            it = out_reports.erase(it);
        } else {
            it++;
        }
    }

    for (auto& [usage, addr_int_rep_id_vector] : their_out_usages_flat) {
        for (auto it = addr_int_rep_id_vector.cbegin(); it != addr_int_rep_id_vector.cend();) {
            if ((*it) >> 24 == dev_addr) {
                it = addr_int_rep_id_vector.erase(it);
            } else {
                it++;
            }
        }
    }

    my_mutex_exit(MutexId::THEIR_USAGES);
    their_descriptor_updated = true;
}
