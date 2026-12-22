#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <tuple>
#include <type_traits>

#include "config.h"
#include "crc.h"
#include "descriptor_parser.h"
#include "device_inputs.h"
#include "fixed_containers.h"
#include "globals.h"
#include "message_log.h"
#include "our_descriptor.h"
#include "platform.h"
#include "remapper.h"
#include "scratch.h"

#define MAX_REPORT_SIZE 64


const uint8_t V_RESOLUTION_BITMASK = (1 << 0);
const uint8_t H_RESOLUTION_BITMASK = (1 << 2);
const uint32_t V_SCROLL_USAGE = 0x00010038;
const uint32_t H_SCROLL_USAGE = 0x000C0238;

const uint32_t LAYERS_USAGE_PAGE = 0xFFF10000;
const uint32_t MACRO_USAGE_PAGE = 0xFFF20000;
const uint32_t EXPR_USAGE_PAGE = 0xFFF30000;
const uint32_t REGISTER_USAGE_PAGE = 0xFFF50000;
const uint32_t MIDI_USAGE_PAGE = 0xFFF70000;
const uint32_t ADC_USAGE_PAGE = 0xFFF80000;
// Targets that make HID Remapper do something.
const uint32_t ACTION_USAGE_PAGE = 0xFFFA0000;
const uint16_t UNLOCK_CONFIG_ACTION = 1;
const uint16_t RESET_ACTION = 2;

// Resetting only happens when what triggers it was seen released since we started,
// so that holding it doesn't make us reset again and again.
static bool reset_armed = false;

const uint32_t ROLLOVER_USAGE = 0x00070001;

const uint16_t STACK_SIZE = 16;

const uint8_t resolution_multiplier_masks[] = {
    V_RESOLUTION_BITMASK,
    H_RESOLUTION_BITMASK,
};

// What set_mapping_from_config() makes from the config. It's all in derived_arena (below).
arena_vector<reverse_mapping_t> reverse_mapping;
arena_vector<passthrough_t> passthroughs;  // in the same order as reverse_mapping, by target
arena_vector<reverse_mapping_t> reverse_mapping_macros;
arena_vector<reverse_mapping_t> reverse_mapping_layers;
// All the targets' sources.
arena_vector<map_source_t> map_sources;

// What update_their_descriptor_derivates() makes, all in one block until it runs again: at
// the top of the scratch area (see scratch_keep()).
template <typename T>
struct kept_array_t {
    T* data_ = NULL;
    size_t size_ = 0;
    T* begin() const { return data_; }
    T* end() const { return data_ + size_; }
    T* data() const { return data_; }
    size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }
    T& operator[](size_t i) const { return data_[i]; }
};

kept_array_t<out_usage_def_t> device_out_usages;

// Our own inputs (the usages in our input reports), packed and sorted by report ID and usage,
// and the ones that aren't array ranges sorted by top-level collection and usage, for lookups.
static packed_input_t our_inputs[OUR_INPUTS_MAX];
static uint16_t nour_inputs = 0;
static uint16_t our_input_order[OUR_INPUTS_MAX];
static uint16_t nour_input_order = 0;
// What find_our_usage() returns for the D-pad's directions when we have a hat switch.
static const packed_input_t our_dpad_direction = { .tlc = REMAPPER_TLC };
uint64_t our_tlcs = 0;  // bit mask of the top-level collections our usages are in
bool have_dpad = false;
usage_def_t our_dpad_usage;  // only valid if have_dpad is true

// A device interface's input that something reads, and where its value goes.
struct used_input_t {
    uint32_t usage;
    uint16_t offset;  // among the interface's device_inputs()
    uint8_t flags;    // USED_INPUT_*
    int32_t* state;      // scaled
    int32_t* raw_state;  // if that's different
};
#define USED_INPUT_SCALED (1 << 0)
#define USED_INPUT_ARRAY (1 << 1)
// An array range input's state for one of the usages in the range.
struct range_state_t {
    uint32_t usage;
    int32_t* state;
};
// What we read from one report of a device interface: parts of the arrays below.
struct report_inputs_t {
    uint16_t interface;
    uint8_t report_id;
    uint16_t first_used;
    uint16_t nused;
    uint16_t first_range;
    uint16_t nranges;  // sorted by usage
    uint16_t first_rollover;
    uint16_t nrollovers;
};
// Made again when devices are plugged in or unplugged, sorted by interface and report ID.
kept_array_t<report_inputs_t> report_inputs;
kept_array_t<used_input_t> used_inputs;  // non-array ones first in each report
kept_array_t<range_state_t> range_states;
kept_array_t<usage_def_t> rollover_usages;  // usage_def_t because array ranges make up their own

arena_vector<sticky_usage_t> sticky_usages;
arena_vector<sticky_layer_reset_t> sticky_layer_resets;
arena_vector<tap_hold_usage_t> tap_hold_usages;

// Our descriptor's array ranges (keyboard keys, say). A custom descriptor's past this many are left out.
#ifndef OUR_ARRAY_RANGES_MAX
#define OUR_ARRAY_RANGES_MAX 16
#endif
fixed_stack<usage_usage_def_t, OUR_ARRAY_RANGES_MAX> our_array_range_usages;

// The input reports of our descriptor. There are usually only a few, but
// their report IDs can be anything from 1 to 255, so they're a short list
// rather than arrays indexed by report ID. A custom descriptor's reports past
// these limits are left out.
#ifndef OUR_REPORTS_MAX
#define OUR_REPORTS_MAX 16
#endif
#ifndef OUR_REPORT_BYTES_MAX
#define OUR_REPORT_BYTES_MAX 512  // all the reports' sizes added up
#endif
struct our_report_t {
    uint8_t id;
    uint16_t size;
    uint8_t* buffer;  // report, previous report, relative mask, absolute mask: size bytes each

    uint8_t* data() const { return buffer; }
    uint8_t* prev() const { return buffer + size; }
    uint8_t* relative_mask() const { return buffer + 2 * size; }
    uint8_t* absolute_mask() const { return buffer + 3 * size; }
};
fixed_stack<our_report_t, OUR_REPORTS_MAX> our_reports;
static uint8_t our_report_buffers[4 * OUR_REPORT_BYTES_MAX];

static our_report_t* find_our_report(uint8_t report_id) {
    for (auto& report : our_reports) {
        if (report.id == report_id) {
            return &report;
        }
    }
    return nullptr;
}

#define OR_BUFSIZE 8
uint8_t outgoing_reports[OR_BUFSIZE][MAX_REPORT_SIZE + 1];
uint8_t or_head = 0;
uint8_t or_tail = 0;
uint8_t or_items = 0;


#define MAX_INPUT_STATES 1024
#define PREV_STATE_OFFSET MAX_INPUT_STATES

int32_t input_state[MAX_INPUT_STATES * 2];
uint32_t used_state_slots = 0;  // how many have ever been handed out since the config was set
// Slots returned by devices that were unplugged, last returned first. Each free slot's
// value holds the next one's index, or -1 (process_mapping() copies the values of all the
// slots to their previous values, nothing else writes a free slot).
int32_t first_free_state_slot = -1;
uint32_t nfree_state_slots = 0;

// Everything that's read as an input, by state_slot_key(). See input_list_t.
// Tables keep pointers to the lists, so they stay where they are until the config
// changes: in chunks, in the order they were added, with an index sorted by key.
struct keyed_input_list_t {
    uint64_t key;
    input_list_t list;
};

class input_lists_t {
    keyed_input_list_t* items = NULL;  // in the order they were added
    uint16_t* order = NULL;            // sorted by key
    uint16_t n = 0;
    uint16_t capacity = 0;

    keyed_input_list_t& at(uint16_t i) const {
        return items[i];
    }

    uint16_t* lower_bound(uint64_t key) {
        return std::lower_bound(order, order + n, key,
            [this](uint16_t i, uint64_t key) { return at(i).key < key; });
    }

public:
    struct iterator {
        const input_lists_t* lists;
        uint16_t i;
        keyed_input_list_t& operator*() const { return lists->at(i); }
        iterator& operator++() {
            i++;
            return *this;
        }
        bool operator!=(const iterator& other) const { return i != other.i; }
    };
    iterator begin() const { return { this, 0 }; }
    iterator end() const { return { this, n }; }

    // Where a list is, for tables that keep an index rather than a pointer.
    uint16_t index_of(const input_list_t* list) const {
        return (const keyed_input_list_t*) ((const uint8_t*) list - offsetof(keyed_input_list_t, list)) - items;
    }
    input_list_t* list_at(uint16_t i) const {
        return &items[i].list;
    }

    input_list_t* find(uint64_t key) {
        uint16_t* it = lower_bound(key);
        return ((it != order + n) && (at(*it).key == key)) ? &at(*it).list : NULL;
    }

    // There mustn't be one for the key already. NULL if there's no room.
    input_list_t* add(uint64_t key, const input_list_t& list) {
        if (n == capacity) {
            return NULL;
        }
        uint16_t i = n;
        at(i) = { key, list };
        uint16_t* pos = lower_bound(key);
        memmove(pos + 1, pos, (order + n - pos) * sizeof(uint16_t));
        *pos = i;
        n++;
        return &at(i).list;
    }

    // Room for this many, from the arena. false if there isn't, then there's room for none.
    bool reserve(arena_t& arena, uint16_t count) {
        items = arena.alloc<keyed_input_list_t>(count);
        order = arena.alloc<uint16_t>(count);
        n = 0;
        capacity = ((items != NULL) && (order != NULL)) ? count : 0;
        return capacity == count;
    }

    // Before the arena is reset.
    void forget() {
        items = NULL;
        order = NULL;
        n = 0;
        capacity = 0;
    }
};
input_lists_t input_lists;

// set_mapping_from_config()'s tables. Any config within the limits (config_store.h) fits,
// with up to OUR_PASSTHROUGH_MAX sources from unmapped passthrough. A config unit is at most
// one of these:
//
// - a mapping: an input list, a source, a reverse mapping and a register pointer,
// - half of a tap/hold/sticky mapping: that, plus four more lists, a sticky usage, a sticky
//   layer reset and a tap-hold usage,
// - four expression ops, each of which can read an input (a list).
//
// A passthrough source is a list and a passthrough_t, also when mappings feed its target too.
// Targets that need what only a reverse mapping has (the scroll axes, our own pages, see
// passthrough_needs_reverse_mapping()) get a source and a reverse mapping instead, for up to
// PASSTHROUGH_FULL_MAX of them.
#ifndef OUR_PASSTHROUGH_MAX
#define OUR_PASSTHROUGH_MAX 256
#endif
#define PASSTHROUGH_FULL_MAX 8
static constexpr size_t LIST_BYTES = sizeof(keyed_input_list_t) + sizeof(uint16_t);
static constexpr size_t MAPPING_BYTES = LIST_BYTES + sizeof(map_source_t) + sizeof(reverse_mapping_t) + sizeof(register_ptrs_t);
static constexpr size_t SPECIAL_MAPPING_BYTES = MAPPING_BYTES + 4 * LIST_BYTES + sizeof(sticky_usage_t) + sizeof(sticky_layer_reset_t) + sizeof(tap_hold_usage_t);
static constexpr size_t UNIT_BYTES = std::max({ MAPPING_BYTES, (SPECIAL_MAPPING_BYTES + 1) / 2, 4 * LIST_BYTES });
static constexpr size_t PASSTHROUGH_BYTES = LIST_BYTES + sizeof(passthrough_t);
static constexpr size_t PASSTHROUGH_FULL_BYTES = sizeof(map_source_t) + sizeof(reverse_mapping_t);
// plus alignment for each of the 12 tables
static constexpr size_t DERIVED_BYTES = CONFIG_UNITS * UNIT_BYTES + OUR_PASSTHROUGH_MAX * PASSTHROUGH_BYTES + PASSTHROUGH_FULL_MAX * PASSTHROUGH_FULL_BYTES + 12 * 8;
static_assert(OUR_PASSTHROUGH_MAX <= UINT16_MAX);
static_assert((OUR_REPORTS_MAX <= 16) && (OUR_ARRAY_RANGES_MAX <= 16));  // passthrough_t::report
alignas(8) static uint8_t derived_buffer[DERIVED_BYTES];
static arena_t derived_arena(derived_buffer, sizeof(derived_buffer));

// The states each list reads (offset/count in input_list_t), as input_state indexes.
#ifndef INPUT_REFS_MAX
#define INPUT_REFS_MAX 2048
#endif
static_assert(2 * MAX_INPUT_STATES <= UINT16_MAX);
static_assert(INPUT_REFS_MAX <= UINT16_MAX);
uint16_t input_refs[INPUT_REFS_MAX];
uint16_t ninput_refs = 0;

// What expressions read for tap/hold/sticky states of inputs that don't have them (an empty list).
static const input_list_t no_derived_input;

// MIDI devices that are plugged in, and their states, by interface_state_key(midi_interface(dev_addr),
// usage, raw). We don't know up front which inputs a MIDI device has, so it gets a state for every
// MIDI input that something reads from its port (or from any port).
struct midi_device_t {
    uint8_t dev_addr;
    uint16_t port;  // port_path()
};
// More MIDI devices than there can be (CFG_TUH_MIDI) are ignored.
#define MAX_MIDI_DEVICES 4
fixed_stack<midi_device_t, MAX_MIDI_DEVICES> midi_devices;
struct midi_state_t {
    uint64_t key;
    int32_t* state;
};
kept_array_t<midi_state_t> midi_states;  // sorted by key

static int32_t accumulated[OUR_INPUTS_MAX];  // our_inputs[] -> relative movement, * 1000
static_assert(OUR_INPUTS_MAX <= 256, "reverse_mapping_t::our_input is 8 bits");
// Which of our_inputs are relative, the only ones accumulated can have anything for.
static uint32_t our_relative_inputs[(OUR_INPUTS_MAX + 31) / 32];
uint8_t layer_state_mask = 1;

kept_array_t<int32_t*> relative_usages;  // device interfaces' states for relative inputs, zeroed every frame

// The kept block is gone after this, see scratch_drop_kept().
static void forget_kept_tables() {
    device_out_usages = {};
    report_inputs = {};
    used_inputs = {};
    range_states = {};
    rollover_usages = {};
    relative_usages = {};
    midi_states = {};
}

// Indexes of the macros waiting to be played. A macro that's triggered when it's full doesn't play.
#define MACRO_QUEUE_SIZE 64
fixed_queue<uint16_t, MACRO_QUEUE_SIZE> macro_queue;

// The macro being played and the step it's on, then the macro that step references
// and the step that one's on, and so on. The last one's step is the one being timed.
struct macro_frame_t {
    uint16_t macro;
    uint16_t entry;
    uint16_t duration_left;
    bool started;  // its step's usages were applied before (relative ones only count once)
};

// Valid macros don't reference themselves, so the most frames there can be is one per
// macro, plus one for a reference that enter_macro_step() then finds to be too deep.
fixed_stack<macro_frame_t, MAX_MACROS + 1> macro_stack;

uint32_t reports_received;
uint32_t reports_sent;
uint32_t processing_time;

// Empty from when a config is loaded until set_mapping_from_config(), so that the
// new config's expressions aren't evaluated before they're checked.
static bool expression_valid[MAX_EXPRESSIONS];  // as many as expressions.size()

// The last value the monitor reported for each input (tlc, usage), the ones that aren't
// zero: a value that goes back to zero is removed. When it's full, a new value isn't
// recorded, so it's reported again until there's room.
#define MONITOR_STATES_SIZE 256  // a power of two
struct monitor_state_t {
    uint32_t usage;
    uint8_t tlc;
    bool used;
    int32_t value;
};
static monitor_state_t monitor_states[MONITOR_STATES_SIZE];

static inline uint16_t monitor_state_home(uint8_t tlc, uint32_t usage) {
    return ((usage * 2654435761u) ^ (tlc * 40503u)) >> (32 - __builtin_ctz(MONITOR_STATES_SIZE));
}

static int32_t monitor_state_get(uint8_t tlc, uint32_t usage) {
    for (uint16_t i = monitor_state_home(tlc, usage);; i = (i + 1) % MONITOR_STATES_SIZE) {
        const monitor_state_t& entry = monitor_states[i];
        if (!entry.used) {
            return 0;
        }
        if ((entry.usage == usage) && (entry.tlc == tlc)) {
            return entry.value;
        }
    }
}

static void monitor_state_set(uint8_t tlc, uint32_t usage, int32_t value) {
    uint16_t i = monitor_state_home(tlc, usage);
    uint16_t probes = 0;
    while (monitor_states[i].used && !((monitor_states[i].usage == usage) && (monitor_states[i].tlc == tlc))) {
        i = (i + 1) % MONITOR_STATES_SIZE;
        if (++probes == MONITOR_STATES_SIZE) {
            return;  // full
        }
    }
    if (value != 0) {
        if (!monitor_states[i].used && (probes == MONITOR_STATES_SIZE - 1)) {
            return;  // the last empty entry: keep one, so that lookups end
        }
        monitor_states[i] = { .usage = usage, .tlc = tlc, .used = true, .value = value };
        return;
    }
    if (!monitor_states[i].used) {
        return;
    }
    // Remove it, moving up the entries after it that it was in the way of.
    monitor_states[i].used = false;
    for (uint16_t j = (i + 1) % MONITOR_STATES_SIZE; monitor_states[j].used; j = (j + 1) % MONITOR_STATES_SIZE) {
        uint16_t home = monitor_state_home(monitor_states[j].tlc, monitor_states[j].usage);
        // Can it stay at j? Only if its home is cyclically in (i, j].
        bool stays = (i < j) ? ((home > i) && (home <= j)) : ((home > i) || (home <= j));
        if (!stays) {
            monitor_states[i] = monitor_states[j];
            monitor_states[j].used = false;
            i = j;
        }
    }
}
uint8_t monitor_bytes_queued = 0;
// Of the last item in the report that's being put together.
uint16_t monitor_prev_port = 0;
uint16_t monitor_prev_page = 0;
uint8_t monitor_prev_tlc = 0;  // intern_tlc()
uint16_t monitor_rotation = 0;
monitor_report_t monitor_report[2] = { { .report_id = REPORT_ID_MONITOR }, { .report_id = REPORT_ID_MONITOR } };
uint8_t monitor_report_idx = 0;

// When expressions compute a register's number from things we only know when they're
// evaluated, we have (at least) this many of them.
#define DEFAULT_NREGISTERS 32
static_assert(MAX_REGISTERS * 32 <= 65536);  // mappings to registers have a 16-bit bit position
static_assert((MAX_MACROS <= 65535) && (MAX_EXPRESSIONS <= 65535));  // usage IDs
// As many as the config uses.
struct registers_t {
    int32_t items[MAX_REGISTERS] = { 0 };
    uint16_t n = 0;

    // Like std::vector's: the ones it had keep their values, new ones are 0.
    void resize(uint16_t count) {
        if (count > n) {
            std::fill(items + n, items + count, 0);
        }
        n = count;
    }
    uint16_t size() const { return n; }
    int32_t* data() { return items; }
    int32_t& operator[](uint16_t i) { return items[i]; }
    int32_t* begin() { return items; }
    int32_t* end() { return items + n; }
};
registers_t registers;
arena_vector<register_ptrs_t> register_ptrs;
uint16_t port_register = 0;  // port_path() the input state ops read from, set with PORT

uint64_t frame_counter = 0;

// Devices we know about, for the list of connected devices and the log. port is the
// port path without the interface.
static fixed_stack<connected_device_t, MAX_CONNECTED_DEVICES> devices;

static connected_device_t* find_device(uint8_t dev_addr) {
    for (auto& device : devices) {
        if (device.dev_addr == dev_addr) {
            return &device;
        }
    }
    return NULL;
}

// Logs it if it's new. Returns false if there's no room.
static bool add_device(uint8_t dev_addr, uint16_t vid, uint16_t pid, uint16_t port);

uint8_t dpad_state = 0;

// Low resolution scrolling: what's left of the movement that hasn't made a whole tick yet,
// from everything that scrolls on the axis.
struct partial_scroll_t {
    int32_t accumulated;
    uint64_t last_movement;
};
static partial_scroll_t partial_scroll[2];  // vertical, horizontal

inline int32_t handle_scroll(uint32_t target_usage, int32_t movement, uint64_t now) {
    // movement is always non-zero
    bool horizontal = (target_usage == H_SCROLL_USAGE);
    if (resolution_multiplier & resolution_multiplier_masks[horizontal]) {  // hi-res
        return movement;
    }
    // lo-res
    partial_scroll_t& partial = partial_scroll[horizontal];
    if (now - partial.last_movement > partial_scroll_timeout) {
        partial.accumulated = 0;
    }
    partial.last_movement = now;
    partial.accumulated += movement;
    int ticks = partial.accumulated / (1000 * RESOLUTION_MULTIPLIER);
    partial.accumulated -= ticks * (1000 * RESOLUTION_MULTIPLIER);
    return ticks * 1000;
}

inline int8_t get_bit(const uint8_t* data, int len, uint16_t bitpos) {
    int byte_no = bitpos / 8;
    int bit_no = bitpos % 8;
    if (byte_no < len) {
        return (data[byte_no] & 1 << bit_no) ? 1 : 0;
    }
    return 0;
}

inline uint32_t get_bits(const uint8_t* data, int len, uint16_t bitpos, uint8_t size) {
    uint32_t value = 0;
    for (int i = 0; i < size; i++) {
        value |= get_bit(data, len, bitpos + i) << i;
    }
    return value;
}

inline void put_bit(uint8_t* data, int len, uint16_t bitpos, uint8_t value) {
    int byte_no = bitpos / 8;
    int bit_no = bitpos % 8;
    if (byte_no < len) {
        data[byte_no] &= ~(1 << bit_no);
        data[byte_no] |= (value & 1) << bit_no;
    }
}

inline void put_bits(uint8_t* data, int len, uint16_t bitpos, uint8_t size, uint32_t value) {
    for (int i = 0; i < size; i++) {
        put_bit(data, len, bitpos + i, (value >> i) & 1);
    }
}

bool needs_to_be_sent(const our_report_t& our_report) {
    uint8_t* report = our_report.data();
    uint8_t* prev_report = our_report.prev();
    uint8_t* relative = our_report.relative_mask();
    uint8_t* absolute = our_report.absolute_mask();

    for (int i = 0; i < our_report.size; i++) {
        if ((report[i] & relative[i]) || ((report[i] & absolute[i]) != (prev_report[i] & absolute[i]))) {
            return true;
        }
    }
    return false;
}

// What a value on the expression stack can be, as far as we can tell without
// evaluating the expression.
struct expr_range_t {
    int32_t min = INT32_MIN;
    int32_t max = INT32_MAX;
};

static expr_range_t make_range(int64_t min, int64_t max) {
    if ((min < INT32_MIN) || (max > INT32_MAX)) {
        return expr_range_t();  // it can overflow
    }
    return (expr_range_t){ (int32_t) min, (int32_t) max };
}

static void need_register(const expr_range_t& number, uint16_t& nregisters) {
    int32_t needed = (number.max == INT32_MAX) ? DEFAULT_NREGISTERS : (number.max / 1000);
    nregisters = std::max<int32_t>(nregisters, std::min<int32_t>(needed, MAX_REGISTERS));
}

// Updates what we know about the values on the stack with an op's results and raises
// nregisters to the highest register number it can use. on_stack is how many values
// there are after the op; the values it took are still there past the end.
static void track_ranges(const expr_elem_t& elem, expr_range_t* stack, int16_t on_stack, uint16_t& nregisters) {
    expr_range_t* top = stack + std::max<int16_t>(on_stack - 1, 0);
    switch (elem.op) {
        case Op::PUSH:
        case Op::PUSH_HEX:
        case Op::PUSH_USAGE:
            *top = make_range((int32_t) elem.val, (int32_t) elem.val);
            break;
        case Op::SCALING:
            *top = make_range(1000, 1000);
            break;
        case Op::EQ:
        case Op::GT:
        case Op::LT:
        case Op::AND:
        case Op::OR:
        case Op::NOT:
        case Op::AUTO_REPEAT:
        case Op::PLUGGED_IN:
        case Op::MACROQ:
        case Op::INPUT_STATE_BINARY:
        case Op::PREV_INPUT_STATE_BINARY:
            *top = make_range(0, 1000);
            break;
        case Op::DUP:
            *top = top[-1];
            break;
        case Op::SWAP:
            std::swap(top[0], top[-1]);
            break;
        case Op::ADD:
            *top = make_range((int64_t) top[0].min + top[1].min, (int64_t) top[0].max + top[1].max);
            break;
        case Op::SUB:
            *top = make_range((int64_t) top[0].min - top[1].max, (int64_t) top[0].max - top[1].min);
            break;
        case Op::MUL: {
            int64_t products[] = {
                (int64_t) top[0].min * top[1].min / 1000,
                (int64_t) top[0].min * top[1].max / 1000,
                (int64_t) top[0].max * top[1].min / 1000,
                (int64_t) top[0].max * top[1].max / 1000,
            };
            *top = make_range(*std::min_element(products, products + 4), *std::max_element(products, products + 4));
            break;
        }
        case Op::MOD:
            // Only for what's usual, a constant.
            if ((top[1].min == top[1].max) && (top[1].min > 0)) {
                *top = make_range((top[0].min < 0) ? -(top[1].max - 1) : 0, top[1].max - 1);
            } else {
                *top = expr_range_t();
            }
            break;
        case Op::MIN:
            *top = make_range(std::min(top[0].min, top[1].min), std::min(top[0].max, top[1].max));
            break;
        case Op::MAX:
            *top = make_range(std::max(top[0].min, top[1].min), std::max(top[0].max, top[1].max));
            break;
        case Op::CLAMP:
            *top = make_range(
                std::min(std::max(top[0].min, top[1].min), top[2].min),
                std::min(std::max(top[0].max, top[1].max), top[2].max));
            break;
        case Op::IFTE:
            *top = make_range(std::min(top[1].min, top[2].min), std::max(top[1].max, top[2].max));
            break;
        case Op::RECALL:
            need_register(*top, nregisters);
            *top = expr_range_t();
            break;
        case Op::STORE:
            need_register(stack[on_stack + 1], nregisters);
            break;
        case Op::DEBUG:
        case Op::EOL:
        case Op::MONITOR:
        case Op::PRINT_IF:
        case Op::PORT:
            // No results.
            break;
        case Op::DEADZONE:
        case Op::DEADZONE2:
            top[0] = expr_range_t();
            top[-1] = expr_range_t();
            break;
        default:
            *top = expr_range_t();
            break;
    }
}

// Also raises nregisters to the highest register number the expression can use.
bool is_expr_valid(uint16_t expr, uint16_t& nregisters) {
    static expr_range_t stack[STACK_SIZE];
    int16_t on_stack = 0;
    uint16_t expr_nregisters = 0;
    for (auto const& elem : expressions[expr]) {
        // should we have a data structure with each op's input/output instead?
        switch (elem.op) {
            case Op::DEBUG:
            case Op::EOL:
                break;
            case Op::PUSH:
            case Op::PUSH_HEX:
            case Op::PUSH_USAGE:
            case Op::AUTO_REPEAT:
            case Op::TIME:
            case Op::SCALING:
            case Op::LAYER_STATE:
            case Op::TIME_SEC:
            case Op::PLUGGED_IN:
            case Op::MACROQ:
                if (on_stack >= STACK_SIZE) {
                    return false;
                }
                on_stack++;
                break;
            case Op::NOT:
            case Op::INPUT_STATE_RAW:
            case Op::INPUT_STATE_BINARY:
            case Op::ABS:
            case Op::SIN:
            case Op::COS:
            case Op::RELU:
            case Op::STICKY_STATE:
            case Op::TAP_STATE:
            case Op::HOLD_STATE:
            case Op::BITWISE_NOT:
            case Op::PREV_INPUT_STATE_RAW:
            case Op::PREV_INPUT_STATE_BINARY:
            case Op::RECALL:
            case Op::SQRT:
            case Op::ROUND:
            case Op::INPUT_STATE_FP32:
            case Op::PREV_INPUT_STATE_FP32:
            case Op::INPUT_STATE:
            case Op::PREV_INPUT_STATE:
            case Op::SIGN:
                if (on_stack < 1) {
                    return false;
                }
                break;
            case Op::DUP:
                if ((on_stack < 1) || (on_stack >= STACK_SIZE)) {
                    return false;
                }
                on_stack++;
                break;
            case Op::ADD:
            case Op::MUL:
            case Op::EQ:
            case Op::GT:
            case Op::MOD:
            case Op::BITWISE_OR:
            case Op::BITWISE_AND:
            case Op::ATAN2:
            case Op::MIN:
            case Op::MAX:
            case Op::DIV:
            case Op::SUB:
            case Op::LT:
            case Op::AND:
            case Op::OR:
                if (on_stack < 2) {
                    return false;
                }
                on_stack--;
                break;
            case Op::CLAMP:
            case Op::IFTE:
                if (on_stack < 3) {
                    return false;
                }
                on_stack -= 2;
                break;
            case Op::STORE:
            case Op::MONITOR:
            case Op::PRINT_IF:
                if (on_stack < 2) {
                    return false;
                }
                on_stack -= 2;
                break;
            case Op::PORT:
                if (on_stack < 1) {
                    return false;
                }
                on_stack--;
                break;
            case Op::DPAD:
                if (on_stack < 4) {
                    return false;
                }
                on_stack -= 3;
                break;
            case Op::SWAP:
                if (on_stack < 2) {
                    return false;
                }
                break;
            case Op::DEADZONE:
                if (on_stack < 3) {
                    return false;
                }
                on_stack -= 1;
                break;
            case Op::DEADZONE2:
                if (on_stack < 4) {
                    return false;
                }
                on_stack -= 2;
                break;
            default:
                printf("unknown op in is_expr_valid()\n");
                return false;
        }
        track_ranges(elem, stack, on_stack, expr_nregisters);
    }
    nregisters = std::max(nregisters, expr_nregisters);
    return true;
}

// Returns the highest register number the (valid) expressions can use.
uint16_t validate_expressions() {
    uint16_t nregisters = 0;
    std::fill(expression_valid, expression_valid + MAX_EXPRESSIONS, false);
    for (uint16_t i = 0; i < expressions.size(); i++) {
        expression_valid[i] = is_expr_valid(i, nregisters);
        if (!expression_valid[i]) {
            printf("Expression %d invalid.\n", i + 1);
        }
    }
    return nregisters;
}

void invalidate_expr_input_cache() {
    for (auto expr : expressions) {
        for (auto& elem : expr) {
            elem.input = NULL;
        }
    }
}

// Which input unmapped passthrough sends to our usage: with gamepad normalization
// on, the normalized input at the same position on the gamepad (see
// our_descriptor_def_t::passthrough_map). 0 means none.
static uint32_t passthrough_source(uint32_t our_usage) {
    if (!normalize_gamepad_inputs || (our_descriptor->passthrough_map == nullptr)) {
        return our_usage;
    }
    const uint32_t (*map)[2] = our_descriptor->passthrough_map;
    uint16_t length = our_descriptor->passthrough_map_length;
    for (uint16_t i = 0; i < length; i++) {
        if (map[i][1] == our_usage) {
            return map[i][0];
        }
    }
    for (uint16_t i = 0; i < length; i++) {
        if (map[i][0] == our_usage) {
            return 0;
        }
    }
    return our_usage;
}

// States derived from an input, each in a state slot of its own.
enum Derived : uint8_t {
    INPUT = 0,
    TAP = 1,
    HOLD = 2,
    STICKY = 3,
    TAP_OR_HOLD = 4,  // for mappings with both flags
};

// Unmapped passthrough has its own state slots (separate from user mappings for the same
// usage) so that inputs can be bound to them selectively, see passthrough_compatible().
// port is a port_path() as mappings have it (which inputs they take), tlc the
// top-level collection the input has to be in (intern_tlc(); 0 = any).
static inline uint64_t state_slot_key(uint32_t usage, uint16_t port, bool raw, bool passthrough, Derived derived, uint8_t tlc) {
    tlc = canonical_tlc(usage, tlc);
    return ((uint64_t) tlc << 56) | ((uint64_t) derived << 50) | (passthrough ? ((uint64_t) 1 << 49) : 0) | (raw ? ((uint64_t) 1 << 48) : 0) | ((uint64_t) port << 32) | usage;
}

static inline uint32_t key_usage(uint64_t key) {
    return key & 0xFFFFFFFF;
}

static inline uint16_t key_port(uint64_t key) {
    return (key >> 32) & 0xFFFF;
}

static inline bool key_raw(uint64_t key) {
    return (key >> 48) & 1;
}

static inline bool key_passthrough(uint64_t key) {
    return (key >> 49) & 1;
}

static inline Derived key_derived(uint64_t key) {
    return (Derived) ((key >> 50) & 0x07);
}

static inline uint8_t key_tlc(uint64_t key) {
    return key >> 56;
}

// Mice and gamepads share usages (X/Y, buttons). Unmapped passthrough doesn't send an
// input from one kind of top-level collection to an output in the other.
enum class TlcGroup : uint8_t {
    OTHER,
    POINTER,
    GAMEPAD,
};

static TlcGroup tlc_group(uint8_t tlc) {
    switch (tlc_usage(tlc)) {
        case 0x00010001:  // Pointer
        case 0x00010002:  // Mouse
            return TlcGroup::POINTER;
        case 0x00010004:  // Joystick
        case 0x00010005:  // Game Pad
        case 0x00010008:  // Multi-axis Controller
            return TlcGroup::GAMEPAD;
        default:
            return TlcGroup::OTHER;
    }
}

static bool tlc_groups_compatible(uint8_t tlc1, uint8_t tlc2) {
    TlcGroup group1 = tlc_group(tlc1);
    TlcGroup group2 = tlc_group(tlc2);
    return (group1 == TlcGroup::OTHER) || (group2 == TlcGroup::OTHER) || (group1 == group2);
}

static int32_t* alloc_state_slot() {
    if (first_free_state_slot >= 0) {
        int32_t* slot = input_state + first_free_state_slot;
        first_free_state_slot = *slot;
        *slot = 0;
        *(slot + PREV_STATE_OFFSET) = 0;
        nfree_state_slots--;
        return slot;
    }
    if (used_state_slots >= MAX_INPUT_STATES) {
        printf("out of input_state slots!\n");
        return NULL;
    }
    return input_state + used_state_slots++;
}

static void free_state_slot(int32_t* slot) {
    *slot = first_free_state_slot;
    *(slot + PREV_STATE_OFFSET) = 0;
    first_free_state_slot = slot - input_state;
    nfree_state_slots++;
}

// What device inputs are at rest, unless the device says otherwise (see input_neutral()).
static int16_t default_neutral(uint32_t usage) {
    return ((usage == 0x00010030) || (usage == 0x00010031) || (usage == 0x00010032) || (usage == 0x00010035)) ? 128 : 0;
}

// Triggers from several devices give the one that's pressed the most. Everything else
// adds up (or for lists only buttons feed, see update_their_descriptor_derivates(), is 0/1).
static Merge default_merge(uint32_t usage) {
    return ((usage == 0x00010033) || (usage == 0x00010034) || (usage == 0x000200C4) || (usage == 0x000200C5)) ? Merge::MAX : Merge::SUM;
}

// One of our own usages: on that page and in our top-level collection.
static inline bool is_ours(uint32_t usage, uint8_t tlc, uint32_t page) {
    return ((usage & 0xFFFF0000) == page) && (canonical_tlc(usage, tlc) == REMAPPER_TLC);
}

// Passthrough to these needs a reverse mapping (and a map_source_t, the scroll axes for
// their partial scrolling state), a passthrough_t doesn't do.
static bool passthrough_needs_reverse_mapping(uint32_t target, uint8_t target_tlc) {
    return (target == V_SCROLL_USAGE) || (target == H_SCROLL_USAGE) ||
           is_ours(target, target_tlc, REGISTER_USAGE_PAGE) || is_ours(target, target_tlc, ACTION_USAGE_PAGE) ||
           is_ours(target, target_tlc, GPIO_USAGE_PAGE) || is_ours(target, target_tlc, DIGIPOT_USAGE_PAGE) ||
           is_ours(target, target_tlc, MACRO_USAGE_PAGE) || is_ours(target, target_tlc, LAYERS_USAGE_PAGE);
}

// What our_input_order is sorted by.
static inline uint64_t our_usage_key(uint8_t tlc, uint32_t usage) {
    return ((uint64_t) tlc << 32) | usage;
}

// Inputs that don't come from devices have a single state of our own:
// a list with one item that's there from the start.
static bool is_own_input(uint32_t usage, Derived derived, uint8_t tlc) {
    return (derived != INPUT) ||
           is_ours(usage, tlc, EXPR_USAGE_PAGE) ||
           is_ours(usage, tlc, REGISTER_USAGE_PAGE) ||
           is_ours(usage, tlc, GPIO_USAGE_PAGE) ||
           is_ours(usage, tlc, ADC_USAGE_PAGE);
}

static inline bool is_own_input(uint64_t key) {
    return is_own_input(key_usage(key), key_derived(key), key_tlc(key));
}

// Device inputs' lists are filled in by update_their_descriptor_derivates().
static input_list_t* assign_input_list(uint32_t usage, uint16_t port, bool raw, bool passthrough = false, Derived derived = INPUT, uint8_t tlc = 0) {
    uint64_t key = state_slot_key(usage, port, raw, passthrough, derived, tlc);
    input_list_t* existing = input_lists.find(key);
    if (existing != NULL) {
        return existing;
    }
    input_list_t list;
    if (is_own_input(usage, derived, tlc)) {
        int32_t* state = alloc_state_slot();
        if (state == NULL) {
            return NULL;
        }
        if (ninput_refs >= INPUT_REFS_MAX) {
            free_state_slot(state);
            return NULL;
        }
        // The next rebuild keeps this item.
        list.offset = ninput_refs;
        list.count = 1;
        input_refs[ninput_refs++] = state - input_state;
    } else {
        list.neutral = default_neutral(usage);
        list.merge = default_merge(usage);
    }
    return input_lists.add(key, list);
}

static inline uint64_t interface_state_key(uint16_t interface, uint32_t usage, bool raw) {
    return ((uint64_t) interface << 33) | (raw ? ((uint64_t) 1 << 32) : 0) | usage;
}

// What a MIDI device's states are keyed by, like a HID interface's (dev_addr << 8 | instance),
// with an instance number HID interfaces don't get.
static inline uint16_t midi_interface(uint8_t dev_addr) {
    return ((uint16_t) dev_addr << 8) | 0xFF;
}

static input_list_t* find_input_list(uint32_t usage, uint16_t port, bool raw, bool passthrough, uint8_t tlc = 0) {
    return input_lists.find(state_slot_key(usage, port, raw, passthrough, INPUT, tlc));
}

static inline const input_list_t* get_input_list(uint32_t usage, uint16_t port, bool raw = false, bool passthrough = false, Derived derived = INPUT, uint8_t tlc = 0) {
    return input_lists.find(state_slot_key(usage, port, raw, passthrough, derived, tlc));
}

static inline const input_list_t* get_derived_input(Derived derived, uint32_t usage, uint16_t port, uint8_t tlc = 0) {
    return get_input_list(usage, port, false, false, derived, tlc);
}

// Our own state for an input that doesn't come from devices, for writing to it.
inline int32_t* get_state_ptr(uint32_t usage, uint16_t port, bool raw = false, Derived derived = INPUT, uint8_t tlc = 0) {
    if (!is_own_input(usage, derived, tlc)) {
        return NULL;
    }
    const input_list_t* list = get_input_list(usage, port, raw, false, derived, tlc);
    return ((list != NULL) && (list->count == 1)) ? input_state + input_refs[list->offset] : NULL;
}

// The input's value: with several devices that have it, merged as the list says;
// with none, neutral. prev = PREV_STATE_OFFSET gives the value from the previous frame.
static inline int32_t input_value(const input_list_t* list, uint32_t prev = 0) {
    const int32_t* states = input_state + prev;
    const uint16_t* state = input_refs + list->offset;
    if (list->count == 1) {
        return states[state[0]];
    }
    if (list->count == 0) {
        return list->neutral;
    }
    switch (list->merge) {
        case Merge::MAX: {
            int32_t value = states[state[0]];
            for (uint16_t i = 1; i < list->count; i++) {
                value = std::max(value, states[state[i]]);
            }
            return value;
        }
        case Merge::ANY:
            for (uint16_t i = 0; i < list->count; i++) {
                if (states[state[i]] != 0) {
                    return 1;
                }
            }
            return 0;
        default: {
            int32_t value = list->neutral;
            for (uint16_t i = 0; i < list->count; i++) {
                value += states[state[i]] - list->neutral;
            }
            return value;
        }
    }
}

// For 32-bit float inputs, which can't be added up: the first device's value.
static inline float input_float(const input_list_t* list, uint32_t prev = 0) {
    int32_t bits = (list->count > 0) ? input_state[input_refs[list->offset] + prev] : 0;
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

// Something feeds the input (inputs nothing feeds don't take part in mappings).
static inline bool has_input(const input_list_t* list) {
    return list->count > 0;
}

// What mappings, layers, macros and tap/hold/sticky see: inputs nothing feeds don't
// take part, so they're 0 rather than neutral (expressions do get neutral).
static inline int32_t mapping_value(const input_list_t* list, uint32_t prev = 0) {
    return has_input(list) ? input_value(list, prev) : 0;
}

// The input was pressed (or the tap/hold state became active) this frame.
static inline bool pressed(const input_list_t* list) {
    return (mapping_value(list) != 0) && (mapping_value(list, PREV_STATE_OFFSET) == 0);
}

// Whether a mapping's source triggers a macro. Like with a button target, a relative
// input does when it moves in the direction the scaling's sign says.
static inline bool macro_source_active(const map_source_t& map_source, uint32_t prev = 0) {
    int32_t value = mapping_value(map_source.input, prev);
    return map_source.is_relative ? ((int64_t) value * map_source.scaling > 0) : (value != 0);
}

static inline bool macro_source_pressed(const map_source_t& map_source) {
    return macro_source_active(map_source) && !macro_source_active(map_source, PREV_STATE_OFFSET);
}

// The index of the macro a macro step references, or -1.
static int32_t macro_reference(config_span_t<macro_usage_t> entry) {
    for (auto const& item : entry) {
        if (is_ours(item.usage, item.tlc, MACRO_USAGE_PAGE) && ((item.usage & 0xFFFF) != 0)) {
            return (item.usage & 0xFFFF) - 1;
        }
    }
    return -1;
}

// Starts the step the last macro_stack frame is on: if it references a macro, that
// macro is played in its place. Past a macro's last step, the step that referenced it
// is done too. A reference to a macro with no steps is a step that takes no time.
static void enter_macro_step() {
    while (!macro_stack.empty()) {
        // Only valid macros get here, so there are no loops; this is in case
        // the config changed while a macro was playing.
        if (macro_stack.size() > macros.size()) {
            macro_stack.clear();
            break;
        }
        macro_frame_t& frame = macro_stack.back();
        if ((frame.macro >= macros.size()) || (frame.entry >= macros[frame.macro].entries.size())) {
            macro_stack.pop_back();
            if (!macro_stack.empty()) {
                macro_stack.back().entry++;
            }
            continue;
        }
        const macro_t& macro = macros[frame.macro];
        frame.duration_left = macro.entry_duration;
        frame.started = false;
        int32_t ref = macro_reference(macro.entries[frame.entry]);
        if (ref < 0) {
            break;
        }
        macro_stack.push_back((macro_frame_t){ .macro = (uint16_t) ref, .entry = 0 });
    }
}

// A macro doesn't do anything if it would never end, because it references itself,
// directly or through other macros, or if one of its steps references more than one
// macro. Neither does one that references a macro like that.
static void validate_macro(uint16_t idx, uint8_t* state) {
    const uint8_t CHECKING = 1;
    const uint8_t CHECKED = 2;
    macro_t& macro = macros[idx];
    state[idx] = CHECKING;
    macro.valid = true;
    for (auto const& entry : macro.entries) {
        int nrefs = 0;
        for (auto const& item : entry) {
            if (!is_ours(item.usage, item.tlc, MACRO_USAGE_PAGE) || ((item.usage & 0xFFFF) == 0)) {
                continue;
            }
            nrefs++;
            uint32_t ref = (item.usage & 0xFFFF) - 1;
            if (ref >= macros.size()) {
                continue;  // there's no such macro, it's one with no steps
            }
            if (state[ref] == CHECKING) {
                macro.valid = false;
            } else {
                if (state[ref] != CHECKED) {
                    validate_macro(ref, state);
                }
                if (!macros[ref].valid) {
                    macro.valid = false;
                }
            }
        }
        if (nrefs > 1) {
            macro.valid = false;
        }
    }
    state[idx] = CHECKED;
}

static void validate_macros() {
    static uint8_t state[MAX_MACROS];
    memset(state, 0, sizeof(state));
    for (uint16_t i = 0; i < macros.size(); i++) {
        if (state[i] == 0) {
            validate_macro(i, state);
        }
    }
}

// Our usage definition for a usage in a top-level collection, or NULL.
static bool is_dpad_direction(uint32_t usage) {
    return (usage == DPAD_USAGE_LEFT) || (usage == DPAD_USAGE_RIGHT) || (usage == DPAD_USAGE_UP) || (usage == DPAD_USAGE_DOWN);
}

static const packed_input_t* find_our_usage(uint8_t tlc, uint32_t usage) {
    uint64_t key = our_usage_key(tlc, usage);
    auto search = std::lower_bound(our_input_order, our_input_order + nour_input_order, key, [](uint16_t i, uint64_t key) {
        return our_usage_key(our_inputs[i].tlc, our_inputs[i].usage) < key;
    });
    if ((search != our_input_order + nour_input_order) && (our_usage_key(our_inputs[*search].tlc, our_inputs[*search].usage) == key)) {
        return &our_inputs[*search];
    }
    if (have_dpad && (tlc == REMAPPER_TLC) && is_dpad_direction(usage)) {
        return &our_dpad_direction;
    }
    return NULL;
}

// Our array range that has a usage in a top-level collection, or NULL.
static const usage_usage_def_t* find_our_array_usage(uint8_t tlc, uint32_t usage) {
    for (auto const& array_usage : our_array_range_usages) {
        if ((usage >= array_usage.usage) && (usage <= array_usage.usage_def.usage_maximum) && (array_usage.usage_def.tlc == tlc)) {
            return &array_usage;
        }
    }
    return NULL;
}

// The (first) top-level collection one of our usages is in.
static uint8_t our_tlc(uint32_t usage) {
    for (uint8_t tlc = 1; tlc < MAX_TLCS; tlc++) {
        if ((our_tlcs & ((uint64_t) 1 << tlc)) && ((find_our_usage(tlc, usage) != NULL) || (find_our_array_usage(tlc, usage) != NULL))) {
            return tlc;
        }
    }
    return 0;
}

// What sources_list is sorted by: target collection, target port, target usage.
static inline uint64_t target_key(uint8_t tlc, uint16_t port, uint32_t usage) {
    return ((uint64_t) tlc << 48) | ((uint64_t) port << 32) | usage;
}

int32_t eval_expr(uint16_t expr, uint64_t now, bool dry_run);

bool set_mapping_from_config() {
    scratch_reset_high_water();
    // All the sources, grouped by target further down. With a lot of mappings this is
    // big, so it only has what we can't get from the mapping later.
    const uint16_t PASSTHROUGH = 0xFFFF;         // not a mapping, reads passthrough_source()
    const uint16_t DEVICE_PASSTHROUGH = 0xFFFE;  // not a mapping, for an output of a device
    struct pending_source_t {
        uint64_t target;  // target_key()
        const input_list_t* input;
        uint16_t mapping;  // index in config_mappings or one of the above
        uint8_t layer_mask;
        bool sticky : 1;
        bool value_x1000 : 1;
    };
    scratch_list<pending_source_t> sources_list;
    // trigger (tlc, derived, port, usage) and layer mask, sorted and merged further down
    struct sticky_key_t {
        uint64_t key;
        uint8_t layer_mask;
    };
    scratch_list<sticky_key_t> sticky_keys;
    scratch_list<uint64_t> tap_hold_keys;  // tlc, port, usage
    scratch_list<uint64_t> mapped_on_layers;  // tlc << 40 | usage << 8 | layer mask
    auto add_mapped_on_layers = [&mapped_on_layers](uint8_t tlc, uint32_t usage, uint8_t layers) {
        mapped_on_layers.push_back(((uint64_t) tlc << 40) | ((uint64_t) usage << 8) | layers);
    };
    uint64_t mapping_tlcs = 0;  // bit mask of top-level collections that mappings' sources are in

    uint16_t nregisters = validate_expressions();
    for (auto const& mapping : config_mappings) {
        if (is_ours(mapping.source_usage, mapping.source_tlc, REGISTER_USAGE_PAGE)) {
            nregisters = std::max<uint16_t>(nregisters, mapping.source_usage & 0xFFFF);
        }
        if (is_ours(mapping.target_usage, mapping.target_tlc, REGISTER_USAGE_PAGE)) {
            nregisters = std::max<uint16_t>(nregisters, mapping.target_usage & 0xFFFF);
        }
    }
    registers.resize(std::min<uint16_t>(nregisters, MAX_REGISTERS));
    invalidate_expr_input_cache();

    reverse_mapping.forget();
    passthroughs.forget();
    reverse_mapping_macros.forget();
    reverse_mapping_layers.forget();
    map_sources.forget();
    sticky_usages.forget();
    sticky_layer_resets.forget();
    tap_hold_usages.forget();
    register_ptrs.forget();
    input_lists.forget();
    derived_arena.reset();
    used_state_slots = 0;
    first_free_state_slot = -1;
    nfree_state_slots = 0;
    ninput_refs = 0;
    // The device interfaces' states go too, update_their_descriptor_derivates() makes new ones.
    forget_kept_tables();
    scratch_drop_kept(NULL, NULL);
    memset(input_state, 0, sizeof(input_state));
    uint32_t gpio_in_mask_ = 0;
    uint32_t gpio_out_mask_ = 0;

    // All at once, because mapped_on_layers grows at the same time.
    size_t max_sources = config_mappings.size();
    if (unmapped_passthrough_layer_mask) {
        max_sources += nour_input_order + (have_dpad ? 4 : 0);
        for (auto const& array_usage : our_array_range_usages) {
            max_sources += array_usage.usage_def.usage_maximum - array_usage.usage + 1;
        }
        max_sources += device_inputs(OUR_OUT_INTERFACE).size();
    }
    // Only so many from unmapped passthrough, see DERIVED_BYTES.
    size_t passthrough_room = std::min<size_t>(max_sources - config_mappings.size(), OUR_PASSTHROUGH_MAX);
    size_t passthrough_dropped = 0;
    size_t npassthrough_full = 0;  // see PASSTHROUGH_FULL_MAX
    max_sources = config_mappings.size() + passthrough_room;
    sources_list.reserve(max_sources);

    // Room for the tables we know the size of (or the most they can take) up front.
    // The rest get theirs once we know how many there are.
    size_t nspecial_mappings = 0;
    for (auto const& mapping : config_mappings) {
        if (mapping.flags & (MAPPING_FLAG_STICKY | MAPPING_FLAG_TAP | MAPPING_FLAG_HOLD)) {
            nspecial_mappings++;
        }
    }
    size_t nexpr_ops = 0;
    for (auto const& expr : expressions) {
        nexpr_ops += expr.size();
    }
    // A mapping's lists, four more for each tap/hold/sticky one, one per expression op, one per passthrough source.
    size_t nlists = config_mappings.size() + 4 * nspecial_mappings + nexpr_ops + passthrough_room;
    bool fits = input_lists.reserve(derived_arena, std::min<size_t>(nlists, UINT16_MAX)) &&
                register_ptrs.reserve(derived_arena, config_mappings.size()) &&
                sticky_layer_resets.reserve(derived_arena, nspecial_mappings);
    // Before mapped_on_layers starts growing.
    sticky_keys.reserve(nspecial_mappings);
    tap_hold_keys.reserve(nspecial_mappings);

    for (size_t i = 0; i < config_mappings.size(); i++) {
        auto const& mapping = config_mappings[i];
        uint8_t layer_mask = mapping.layer_mask;
        uint16_t source_port = mapping.source_port;
        uint8_t source_tlc = canonical_tlc(mapping.source_usage, mapping.source_tlc);
        if (is_own_input(mapping.source_usage, INPUT, source_tlc)) {
            source_port = 0;
        }
        mapping_tlcs |= (uint64_t) 1 << source_tlc;
        uint16_t target_port = mapping.target_port;
        uint8_t target_tlc = canonical_tlc(mapping.target_usage, mapping.target_tlc);
        if (is_ours(mapping.target_usage, target_tlc, LAYERS_USAGE_PAGE)) {
            uint16_t layer = mapping.target_usage & 0xFFFF;
            if (mapping.flags & MAPPING_FLAG_STICKY) {
                // sticky layer-triggering mappings are forces to NOT be present on the layer they trigger
                layer_mask &= ~(1 << layer);
                // but for unmapped passthrough purposes we pretend they are
                add_mapped_on_layers(source_tlc, mapping.source_usage, (1 << layer) & ((1 << NLAYERS) - 1));
            } else {
                // non-sticky layer-triggering mappings are forced to BE present on the layer they trigger
                layer_mask |= (1 << layer) & ((1 << NLAYERS) - 1);
            }
        }

        if (is_ours(mapping.target_usage, target_tlc, GPIO_USAGE_PAGE)) {
            uint16_t pin = mapping.target_usage & 0xFFFF;
            gpio_out_mask_ |= 1 << pin;
        }

        if (is_ours(mapping.source_usage, source_tlc, GPIO_USAGE_PAGE)) {
            uint16_t pin = mapping.source_usage & 0xFFFF;
            gpio_in_mask_ |= 1 << pin;
        }

        bool tap = (mapping.flags & MAPPING_FLAG_TAP) != 0;
        bool hold = (mapping.flags & MAPPING_FLAG_HOLD) != 0;
        // Macros are triggered by a press; a sticky flag doesn't change that.
        bool sticky = ((mapping.flags & MAPPING_FLAG_STICKY) != 0) &&
                      !is_ours(mapping.target_usage, target_tlc, MACRO_USAGE_PAGE);
        Derived trigger = tap ? (hold ? TAP_OR_HOLD : TAP) : (hold ? HOLD : INPUT);

        if (assign_input_list(mapping.source_usage, source_port, false, false, INPUT, source_tlc) &&
            ((trigger == INPUT) ||
                (assign_input_list(mapping.source_usage, source_port, false, false, TAP, source_tlc) &&
                    assign_input_list(mapping.source_usage, source_port, false, false, HOLD, source_tlc) &&
                    assign_input_list(mapping.source_usage, source_port, false, false, TAP_OR_HOLD, source_tlc))) &&
            (!sticky || assign_input_list(mapping.source_usage, source_port, false, false, STICKY, source_tlc))) {
            const input_list_t* trigger_input = get_derived_input(trigger, mapping.source_usage, source_port, source_tlc);
            const input_list_t* sticky_input = sticky ? get_derived_input(STICKY, mapping.source_usage, source_port, source_tlc) : NULL;
            bool value_x1000 = (trigger == INPUT) &&
                               (is_ours(mapping.source_usage, source_tlc, EXPR_USAGE_PAGE) ||
                                   is_ours(mapping.source_usage, source_tlc, REGISTER_USAGE_PAGE));
            sources_list.push_back((pending_source_t){
                .target = target_key(target_tlc, target_port, mapping.target_usage),
                .input = sticky ? sticky_input : trigger_input,
                .mapping = (uint16_t) i,
                .layer_mask = layer_mask,
                .sticky = sticky,
                .value_x1000 = value_x1000,
            });

            if (sticky) {
                sticky_keys.push_back({ ((uint64_t) source_tlc << 56) | ((uint64_t) trigger << 48) | ((uint64_t) source_port << 32) | mapping.source_usage, layer_mask });
                if (is_ours(mapping.target_usage, target_tlc, LAYERS_USAGE_PAGE)) {
                    sticky_layer_resets.push_back((sticky_layer_reset_t){
                        .trigger = trigger_input,
                        .sticky_state = get_state_ptr(mapping.source_usage, source_port, false, STICKY, source_tlc),
                        .layer_mask = layer_mask,
                        .layer = (uint8_t) (mapping.target_usage & 0xFFFF),
                    });
                }
            }
            if (trigger != INPUT) {
                tap_hold_keys.push_back(((uint64_t) source_tlc << 48) | ((uint64_t) source_port << 32) | mapping.source_usage);
            }

            uint16_t number = mapping.source_usage & 0xFFFF;
            if (is_ours(mapping.source_usage, source_tlc, REGISTER_USAGE_PAGE) && (number >= 1) && (number <= registers.size())) {
                register_ptrs.push_back((register_ptrs_t){
                    .register_ptr = &registers[number - 1],
                    .state_ptr = get_state_ptr(mapping.source_usage, source_port, false, INPUT, source_tlc),
                });
            }
        }
        // if a usage appears in an expression, consider it mapped
        uint16_t expr = (mapping.source_usage & 0xFFFF) - 1;
        if (is_ours(mapping.source_usage, source_tlc, EXPR_USAGE_PAGE) && (expr < expressions.size())) {
            for (auto const& elem : expressions[expr]) {
                if (op_pushes_usage(elem.op)) {
                    uint8_t elem_tlc = canonical_tlc(elem.val, elem.tlc);
                    add_mapped_on_layers(elem_tlc, elem.val, layer_mask);
                    mapping_tlcs |= (uint64_t) 1 << elem_tlc;

                    // if a GPIO pin usage appears in an expression, it's an "in" pin
                    if (is_ours(elem.val, elem_tlc, GPIO_USAGE_PAGE)) {
                        uint16_t pin = elem.val & 0xFFFF;
                        gpio_in_mask_ |= 1 << pin;
                    }
                }
            }
        }
        add_mapped_on_layers(source_tlc, mapping.source_usage, layer_mask);  // usage mapped on any port is considered to be mapped
    }

    // The lists the expressions read, as they'd find them in the first frame.
    port_register = 0;
    for (uint16_t i = 0; i < expressions.size(); i++) {
        eval_expr(i, 0, true);
    }
    port_register = 0;

    my_mutex_enter(MutexId::MACROS);
    validate_macros();
    // Queued macros' indexes are the old config's.
    macro_queue.clear();
    macro_stack.clear();
    for (auto const& macro : macros) {
        for (auto const& usages : macro.entries) {
            for (auto const& item : usages) {
                if (is_ours(item.usage, item.tlc, GPIO_USAGE_PAGE)) {
                    uint16_t pin = item.usage & 0xFFFF;
                    gpio_out_mask_ |= 1 << pin;
                }
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);

    std::sort(sticky_keys.begin(), sticky_keys.end(), [](const sticky_key_t& a, const sticky_key_t& b) { return a.key < b.key; });
    if (!sticky_keys.empty()) {
        auto last = sticky_keys.begin();
        for (auto it = last + 1; it != sticky_keys.end(); it++) {
            if (it->key == last->key) {
                last->layer_mask |= it->layer_mask;
            } else {
                *++last = *it;
            }
        }
        sticky_keys.set_end(last + 1);
    }
    std::sort(tap_hold_keys.begin(), tap_hold_keys.end());
    tap_hold_keys.set_end(std::unique(tap_hold_keys.begin(), tap_hold_keys.end()));

    fits = fits &&
           sticky_usages.reserve(derived_arena, sticky_keys.size()) &&
           tap_hold_usages.reserve(derived_arena, tap_hold_keys.size());

    for (auto const& [key, layer_mask] : sticky_keys) {
        uint32_t usage = key & 0xFFFFFFFF;
        uint16_t port = (key >> 32) & 0xFFFF;
        Derived trigger = (Derived) ((key >> 48) & 0xFF);
        uint8_t tlc = key >> 56;
        sticky_usages.push_back((sticky_usage_t){
            .trigger = get_derived_input(trigger, usage, port, tlc),
            .sticky_state = get_state_ptr(usage, port, false, STICKY, tlc),
            .layer_mask = layer_mask,
        });
    }

    for (auto const key : tap_hold_keys) {
        uint32_t usage = key & 0xFFFFFFFF;
        uint16_t port = (key >> 32) & 0xFFFF;
        uint8_t tlc = key >> 48;
        tap_hold_usages.push_back((tap_hold_usage_t){
            .input = get_input_list(usage, port, false, false, INPUT, tlc),
            .tap_state = get_state_ptr(usage, port, false, TAP, tlc),
            .hold_state = get_state_ptr(usage, port, false, HOLD, tlc),
            .tap_or_hold_state = get_state_ptr(usage, port, false, TAP_OR_HOLD, tlc),
            .pressed_at = 0,
        });
    }

    if (unmapped_passthrough_layer_mask) {
        std::sort(mapped_on_layers.begin(), mapped_on_layers.end());

        // The layers an input is mapped on, by mappings from any top-level collection or
        // from ones that could be passed through to our_tlc.
        auto mapped_layers = [&mapped_on_layers, mapping_tlcs](uint32_t usage, uint8_t our_tlc) -> uint8_t {
            uint8_t layers = 0;
            for (uint8_t tlc = 0; tlc < MAX_TLCS; tlc++) {
                if ((mapping_tlcs & ((uint64_t) 1 << tlc)) && ((tlc == 0) || tlc_groups_compatible(tlc, our_tlc))) {
                    uint64_t key = ((uint64_t) tlc << 32) | usage;
                    auto search = std::lower_bound(mapped_on_layers.begin(), mapped_on_layers.end(), key << 8);
                    for (; (search != mapped_on_layers.end()) && ((*search >> 8) == key); search++) {
                        layers |= *search & 0xFF;
                    }
                }
            }
            return layers;
        };

        auto add_passthrough = [&](uint8_t target_tlc, uint32_t target) {
            uint32_t source = passthrough_source(target);
            if (source == 0) {
                return;
            }
            uint8_t unmapped_layers = unmapped_passthrough_layer_mask & ~mapped_layers(source, target_tlc);
            if (unmapped_layers) {
                bool full = passthrough_needs_reverse_mapping(target, target_tlc);
                if ((sources_list.size() == max_sources) || (full && (npassthrough_full == PASSTHROUGH_FULL_MAX))) {
                    passthrough_dropped++;
                    return;
                }
                npassthrough_full += full;
                const input_list_t* input = assign_input_list(source, 0, false, true);
                if (input != NULL) {
                    sources_list.push_back((pending_source_t){
                        .target = target_key(target_tlc, 0, target),
                        .input = input,
                        .mapping = PASSTHROUGH,
                        .layer_mask = unmapped_layers,
                    });
                }
            }
        };

        for (uint16_t i = 0; i < nour_input_order; i++) {
            add_passthrough(our_inputs[our_input_order[i]].tlc, our_inputs[our_input_order[i]].usage);
        }
        if (have_dpad) {
            for (uint32_t dpad_usage : { DPAD_USAGE_LEFT, DPAD_USAGE_RIGHT, DPAD_USAGE_UP, DPAD_USAGE_DOWN }) {
                if (find_our_usage(REMAPPER_TLC, dpad_usage) == &our_dpad_direction) {
                    add_passthrough(REMAPPER_TLC, dpad_usage);
                }
            }
        }

        for (auto const& array_usage : our_array_range_usages) {
            for (uint32_t usage = array_usage.usage; usage <= array_usage.usage_def.usage_maximum; usage++) {
                add_passthrough(array_usage.usage_def.tlc, usage);
            }
        }

        for (auto const& input : device_inputs(OUR_OUT_INTERFACE)) {
            {
                uint32_t usage = input.usage;
                uint8_t unmapped_layers = unmapped_passthrough_layer_mask & ~mapped_layers(usage, 0);
                bool full = passthrough_needs_reverse_mapping(usage, 0);
                if (unmapped_layers && ((sources_list.size() == max_sources) || (full && (npassthrough_full == PASSTHROUGH_FULL_MAX)))) {
                    passthrough_dropped++;
                } else if (unmapped_layers) {
                    npassthrough_full += full;
                    const input_list_t* input = assign_input_list(usage, 0, false, true);
                    if (input != NULL) {
                        // to any device's output
                        sources_list.push_back((pending_source_t){
                            .target = target_key(0, 0, usage),
                            .input = input,
                            .mapping = DEVICE_PASSTHROUGH,
                            .layer_mask = unmapped_layers,
                        });
                    }
                }
            }
        }
    }

    bool scratch_failed = sources_list.failed() || mapped_on_layers.failed() || tap_hold_keys.failed() || sticky_keys.failed();
    mapped_on_layers.release();
    tap_hold_keys.release();
    sticky_keys.release();
    if (passthrough_dropped > 0) {
        printf("Unmapped passthrough: %u inputs over the limit (%u, %u that need a reverse mapping) left out.\n", (unsigned) passthrough_dropped, OUR_PASSTHROUGH_MAX, PASSTHROUGH_FULL_MAX);
    }

    // Group the sources by target. The order of sources within a target doesn't
    // matter (std::sort isn't stable, but it's deterministic).
    std::sort(sources_list.begin(), sources_list.end(), [](auto const& a, auto const& b) {
        return a.target < b.target;
    });

    // Passthrough sources get a passthrough_t, unless their target needs a reverse mapping.
    auto compact_source = [](const pending_source_t& source) {
        return (source.mapping >= DEVICE_PASSTHROUGH) &&
               !passthrough_needs_reverse_mapping(source.target & 0xFFFFFFFF, source.target >> 48);
    };

    // Reserve exactly, so the vectors don't grow by doubling.
    size_t n_macros = 0;
    size_t n_layers = 0;
    size_t n_others = 0;
    size_t n_passthroughs = 0;
    // A target gets a reverse mapping if any of its sources isn't a compact passthrough one.
    for (auto group_start = sources_list.begin(); group_start != sources_list.end();) {
        auto group_end = group_start;
        bool has_rev_map = false;
        for (; (group_end != sources_list.end()) && (group_end->target == group_start->target); group_end++) {
            if (compact_source(*group_end)) {
                n_passthroughs++;
            } else {
                has_rev_map = true;
            }
        }
        uint32_t target = group_start->target & 0xFFFFFFFF;
        uint8_t target_tlc = group_start->target >> 48;
        group_start = group_end;
        if (!has_rev_map) {
            continue;
        }
        if (is_ours(target, target_tlc, MACRO_USAGE_PAGE)) {
            n_macros++;
        } else if (is_ours(target, target_tlc, LAYERS_USAGE_PAGE)) {
            n_layers++;
        } else {
            n_others++;
        }
    }
    fits = fits &&
           reverse_mapping_macros.reserve(derived_arena, n_macros) &&
           reverse_mapping_layers.reserve(derived_arena, n_layers) &&
           reverse_mapping.reserve(derived_arena, n_others) &&
           passthroughs.reserve(derived_arena, n_passthroughs) &&
           map_sources.reserve(derived_arena, sources_list.size() - n_passthroughs);  // exactly, first_source points into it
    fits = fits && !scratch_failed;
    if (!fits) {
        // Can't happen within the limits, see DERIVED_BYTES (and the scratch area's size).
        printf("The tables made from the config don't fit, nothing is mapped.\n");
        log_message(LogType::GENERAL, "Out of room for the configuration.");
        reverse_mapping.forget();
        passthroughs.forget();
        reverse_mapping_macros.forget();
        reverse_mapping_layers.forget();
        map_sources.forget();
        sticky_usages.forget();
        sticky_layer_resets.forget();
        tap_hold_usages.forget();
        register_ptrs.forget();
    }

    for (auto group_start = sources_list.begin(); fits && (group_start != sources_list.end());) {
        uint64_t port_target = group_start->target;
        auto group_end = group_start;
        while ((group_end != sources_list.end()) && (group_end->target == port_target)) {
            group_end++;
        }
        uint16_t target_port = (port_target >> 32) & 0xFFFF;
        uint32_t target = port_target & 0xFFFFFFFF;
        uint8_t target_tlc = port_target >> 48;
        reverse_mapping_t rev_map = {
            .target = target,
            .target_port = target_port,
            .target_tlc = target_tlc,
        };
        auto sources_begin = group_start;
        rev_map.first_source = map_sources.data() + map_sources.size();
        bool has_rev_map = false;
        for (auto it = group_start; it != group_end; it++) {
            if (compact_source(*it)) {
                continue;  // a passthrough_t, below
            }
            has_rev_map = true;
            map_source_t source = {
                .usage = target,
                .sticky = it->sticky,
                .value_x1000 = it->value_x1000,
                .layer_mask = it->layer_mask,
                .input = it->input,
            };
            if (it->mapping == PASSTHROUGH) {
                source.usage = passthrough_source(target);
            } else if (it->mapping != DEVICE_PASSTHROUGH) {
                auto const& mapping = config_mappings[it->mapping];
                source.usage = mapping.source_usage;
                source.scaling = mapping.scaling;
                source.tap = (mapping.flags & MAPPING_FLAG_TAP) != 0;
                source.hold = (mapping.flags & MAPPING_FLAG_HOLD) != 0;
            }
            map_sources.push_back(source);
        }
        rev_map.nsources = map_sources.data() + map_sources.size() - rev_map.first_source;
        group_start = group_end;
        // Where the value goes, as a passthrough_t has it (see passthrough_own_usage()).
        uint8_t own_kind = PASSTHROUGH_OWN_NONE;
        uint16_t own_index = 0;
        uint8_t own_report = 0;
        if (our_descriptor->default_value != nullptr) {
            rev_map.default_value = our_descriptor->default_value(target);
        }
        if (is_ours(target, target_tlc, DIGIPOT_USAGE_PAGE) && ((target & 0xFFFF) <= 3)) {
            rev_map.default_value = 128;
        }
        if (is_ours(target, target_tlc, GPIO_USAGE_PAGE)) {
            rev_map.own_usage = (out_usage_def_t){
                .data = gpio_out_state,
                .len = sizeof(gpio_out_state),
                .size = 1,
                .bitpos = (uint16_t) (target & 0xFFFF),
            };
            rev_map.has_own_usage = true;
        } else if (is_ours(target, target_tlc, DIGIPOT_USAGE_PAGE)) {
            rev_map.own_usage = (out_usage_def_t){
                .data = (uint8_t*) digipot_state,
                .len = sizeof(digipot_state),
                .size = 9,
                .bitpos = (uint16_t) ((target & 0xFFFF) * 16),
            };
            rev_map.has_own_usage = true;
        } else if (is_ours(target, target_tlc, DPAD_USAGE_PAGE) && have_dpad) {
            rev_map.own_usage = (out_usage_def_t){
                .data = &dpad_state,
                .len = sizeof(dpad_state),
                .size = 1,
                .bitpos = (uint16_t) (((target & 0xFFFF) - 1) & 0x03),
            };
            rev_map.has_own_usage = true;
            own_kind = PASSTHROUGH_OWN_DPAD;
        } else if (is_ours(target, target_tlc, REGISTER_USAGE_PAGE)) {
            uint16_t number = target & 0xFFFF;
            if ((number >= 1) && (number <= registers.size())) {
                rev_map.own_usage = (out_usage_def_t){
                    .data = (uint8_t*) registers.data(),
                    .len = (uint16_t) (registers.size() * sizeof(registers[0])),
                    .size = 8 * sizeof(registers[0]),
                    .bitpos = (uint16_t) ((number - 1) * 8 * sizeof(registers[0])),
                };
                rev_map.has_own_usage = true;
            }
        } else {
            const usage_usage_def_t* array_usage = find_our_array_usage(target_tlc, target);
            if (array_usage != NULL) {
                our_report_t* our_report = find_our_report(array_usage->usage_def.report_id);
                if (our_report != nullptr) {
                    rev_map.own_usage = (out_usage_def_t){
                        .data = our_report->data(),
                        .len = our_report->size,
                        .size = array_usage->usage_def.size,
                        .bitpos = array_usage->usage_def.bitpos,
                        .array_count = (uint8_t) std::min<uint32_t>(array_usage->usage_def.count, 255),
                        .array_index = array_usage->usage_def.logical_minimum + target - array_usage->usage,
                    };
                    rev_map.has_own_usage = true;
                    if (target - array_usage->usage <= UINT16_MAX) {
                        own_kind = PASSTHROUGH_OWN_ARRAY;
                        own_index = target - array_usage->usage;
                        own_report = ((array_usage - our_array_range_usages.begin()) << 4) | (our_report - our_reports.begin());
                    }
                }
            } else {
                const packed_input_t* found = find_our_usage(target_tlc, target);
                if (found != NULL) {
                    const usage_def_t our_usage = unpack_input(*found);
                    our_report_t* our_report = find_our_report(our_usage.report_id);
                    if (our_report != nullptr) {
                        rev_map.own_usage = (out_usage_def_t){
                            .data = our_report->data(),
                            .len = our_report->size,
                            .size = our_usage.size,
                            .bitpos = our_usage.bitpos,
                        };
                        rev_map.has_own_usage = true;
                        rev_map.is_relative = our_usage.is_relative;
                        if ((found >= our_inputs) && (found < our_inputs + nour_inputs)) {
                            own_kind = PASSTHROUGH_OWN_INPUT;
                            own_index = found - our_inputs;
                            rev_map.our_input = own_index;
                            own_report = our_report - our_reports.begin();
                        }
                    }
                }
            }
        }
        if (has_rev_map) {
            if (is_ours(target, target_tlc, MACRO_USAGE_PAGE)) {
                reverse_mapping_macros.push_back(std::move(rev_map));
            } else if (is_ours(target, target_tlc, LAYERS_USAGE_PAGE)) {
                reverse_mapping_layers.push_back(std::move(rev_map));
            } else {
                rev_map.first_passthrough = passthroughs.size();
                reverse_mapping.push_back(std::move(rev_map));
            }
        }
        // A target that only passthrough feeds has no reverse mapping, its first passthrough_t
        // has what it would have.
        bool leads = !has_rev_map;
        for (auto it = sources_begin; it != group_end; it++) {
            if (!compact_source(*it)) {
                continue;
            }
            passthrough_t passthrough = {
                .target = target,
                .list = input_lists.index_of(it->input),
                .target_tlc = target_tlc,
                .layer_mask = it->layer_mask,
                .flags = (uint8_t) ((it->mapping == DEVICE_PASSTHROUGH) ? PASSTHROUGH_FROM_HOST : 0),
            };
            if (leads) {
                passthrough.own_index = own_index;
                passthrough.report = own_report;
                passthrough.default_value = rev_map.default_value;
                passthrough.flags |= PASSTHROUGH_LEADS |
                                     (rev_map.is_relative ? PASSTHROUGH_TARGET_RELATIVE : 0) |
                                     (rev_map.has_own_usage ? own_kind : PASSTHROUGH_OWN_NONE);
                leads = false;
            }
            passthroughs.push_back(passthrough);
            if (has_rev_map) {
                reverse_mapping.back().has_passthroughs = true;
            }
        }
    }

    sources_list.release();
    printf("Config tables: %u of %u bytes; this rebuild used up to %u of the scratch area's %u bytes.\n", (unsigned) derived_arena.bytes_used(), (unsigned) sizeof(derived_buffer), (unsigned) scratch_high_water(), (unsigned) scratch_size());
#ifdef MEMORY_CHECKS
    log_message(LogType::GENERAL, "Config tables: %u of %u bytes, scratch used up to %u of %u", (unsigned) derived_arena.bytes_used(), (unsigned) sizeof(derived_buffer), (unsigned) scratch_high_water(), (unsigned) scratch_size());
#endif

    set_gpio_inout_masks(gpio_in_mask_, gpio_out_mask_);
    update_their_descriptor_derivates();

    return fits;
}

bool differ_on_absolute(const uint8_t* report1, const uint8_t* report2, const our_report_t& our_report) {
    uint8_t* absolute = our_report.absolute_mask();

    for (int i = 0; i < our_report.size; i++) {
        if ((report1[i] & absolute[i]) != (report2[i] & absolute[i])) {
            return true;
        }
    }

    return false;
}

void aggregate_relative(uint8_t* prev_report, const uint8_t* report, const our_report_t& our_report) {
    uint16_t report_size = our_report.size;
    auto first = std::lower_bound(our_inputs, our_inputs + nour_inputs, our_report.id, [](const packed_input_t& a, uint8_t id) { return a.report_id < id; });
    for (auto input = first; (input != our_inputs + nour_inputs) && (input->report_id == our_report.id); input++) {
        const packed_input_t& usage_def = *input;
        if (usage_def.flags & DEVICE_INPUT_RELATIVE) {
            int32_t val1 = get_bits(report, report_size, usage_def.bitpos, usage_def.size);
            if (usage_def.logical_minimum < 0) {
                if (val1 & (1 << (usage_def.size - 1))) {
                    val1 |= 0xFFFFFFFF << usage_def.size;
                }
            }
            if (val1) {
                int32_t val2 = get_bits(prev_report, report_size, usage_def.bitpos, usage_def.size);
                if (usage_def.logical_minimum < 0) {
                    if (val2 & (1 << (usage_def.size - 1))) {
                        val2 |= 0xFFFFFFFF << usage_def.size;
                    }
                }

                put_bits(prev_report, report_size, usage_def.bitpos, usage_def.size, val1 + val2);
            }
        }
    }
}

static uint8_t dpad_table[16] = { 8, 6, 2, 8, 0, 7, 1, 0, 4, 5, 3, 4, 8, 6, 2, 8 };

static inline uint8_t dpad(bool left, bool right, bool up, bool down) {
    uint8_t index = left | (right << 1) | (up << 2) | (down << 3);
    return dpad_table[index];
}

// Something is plugged in where the port path says (0 means anywhere, and is always true).
static bool any_device_on(uint16_t port) {
    if (port == 0) {
        return true;
    }
    for (auto const& info : interfaces) {
        if (info.used && port_path_matches(port, info.port)) {
            return true;
        }
    }
    for (auto const& midi_device : midi_devices) {
        if (port_path_matches(port, midi_device.port)) {
            return true;
        }
    }
    return false;
}

// What's on the expression stack: a number and, for usages, the top-level collection
// (intern_tlc(); 0 = any) that the input state ops look for the input in. Everything else
// only uses the number: what it computes has no collection, but ops that move or pick
// values (dup, swap, ifte...) copy both.
struct stack_value_t {
    int32_t val;
    uint32_t tlc;

    stack_value_t& operator=(int32_t new_val) {
        val = new_val;
        tlc = 0;
        return *this;
    }
    operator int32_t() const {
        return val;
    }
};

// An expression's input state ops read the list they find the first time, so the
// usages and ports they read are as good as constants. We find out what they are
// with a dry run when the config changes (see set_mapping_from_config()).
static const input_list_t* expr_input(const stack_value_t& usage, bool raw, bool dry_run) {
    if (dry_run) {
        return assign_input_list(usage, port_register, raw, false, INPUT, usage.tlc);
    }
    return find_input_list(usage, port_register, raw, false, usage.tlc);
}

// With dry_run, it only assigns the input lists the expression reads, it doesn't
// store, print or monitor anything.
int32_t eval_expr(uint16_t expr, uint64_t now, bool dry_run) {
    static stack_value_t stack[STACK_SIZE];
    bool debug = false;
    int16_t ptr = -1;
    if ((expr >= expressions.size()) || !expression_valid[expr]) {
        return 0;
    }
    for (auto& elem : expressions[expr]) {
        switch (elem.op) {
            case Op::PUSH:
                stack[++ptr] = elem.val;
                break;
            case Op::PUSH_HEX:
            case Op::PUSH_USAGE:
                stack[++ptr] = elem.val;
                stack[ptr].tlc = elem.tlc;
                break;
            case Op::INPUT_STATE_RAW:
                if (elem.input == NULL) {
                    elem.input = expr_input(stack[ptr], true, dry_run);
                }
                stack[ptr] = (elem.input != NULL) ? input_value(elem.input) * 1000 : 0;
                break;
            case Op::ADD:
                stack[ptr - 1] = stack[ptr - 1] + stack[ptr];
                ptr--;
                break;
            case Op::MUL:
                stack[ptr - 1] = (int64_t) stack[ptr - 1] * stack[ptr] / 1000;
                ptr--;
                break;
            case Op::EQ:
                stack[ptr - 1] = (stack[ptr - 1] == stack[ptr]) * 1000;
                ptr--;
                break;
            case Op::TIME:
                stack[++ptr] = (now * 1000) & 0x7fffffff;
                break;
            case Op::MOD:
                stack[ptr - 1] = stack[ptr - 1] % stack[ptr];
                ptr--;
                break;
            case Op::GT:
                stack[ptr - 1] = (stack[ptr - 1] > stack[ptr]) * 1000;
                ptr--;
                break;
            case Op::NOT:
                stack[ptr] = (!stack[ptr]) * 1000;
                break;
            case Op::INPUT_STATE_BINARY:
                if (elem.input == NULL) {
                    elem.input = expr_input(stack[ptr], false, dry_run);
                }
                stack[ptr] = (elem.input != NULL) ? !!input_value(elem.input) * 1000 : 0;
                break;
            case Op::ABS:
                stack[ptr] = labs(stack[ptr]);
                break;
            case Op::DUP:
                stack[ptr + 1] = stack[ptr];
                ptr++;
                break;
            case Op::SIN:
                stack[ptr] = sinf((float) stack[ptr] * 3.14159265f / 180000.0f) * 1000;
                break;
            case Op::COS:
                stack[ptr] = cosf((float) stack[ptr] * 3.14159265f / 180000.0f) * 1000;
                break;
            case Op::DEBUG:
                if (!dry_run) {
                    debug = true;
                    printf("\nexpr %d\n", expr + 1);
                }
                break;
            case Op::AUTO_REPEAT:
                // Relative outputs always repeat; the op stays for existing expressions.
                stack[++ptr] = 1000;
                break;
            case Op::RELU:
                if (stack[ptr] < 0) {
                    stack[ptr] = 0;
                }
                break;
            case Op::SCALING:
                stack[++ptr] = 1000;
                break;
            case Op::CLAMP:
                if (stack[ptr - 2] < stack[ptr - 1]) {
                    stack[ptr - 2] = stack[ptr - 1];
                }
                if (stack[ptr - 2] > stack[ptr]) {
                    stack[ptr - 2] = stack[ptr];
                }
                ptr -= 2;
                break;
            case Op::LAYER_STATE:
                stack[++ptr] = layer_state_mask;
                break;
            case Op::STICKY_STATE:
            case Op::TAP_STATE:
            case Op::HOLD_STATE:
                // These states only exist for inputs that have mappings with that flag.
                if (elem.input == NULL) {
                    elem.input = get_derived_input(
                        (elem.op == Op::STICKY_STATE) ? STICKY : ((elem.op == Op::TAP_STATE) ? TAP : HOLD),
                        stack[ptr], port_register, stack[ptr].tlc);
                    if (elem.input == NULL) {
                        elem.input = &no_derived_input;
                    }
                }
                stack[ptr] = (elem.op == Op::STICKY_STATE) ? input_value(elem.input) : input_value(elem.input) * 1000;
                break;
            case Op::BITWISE_OR:
                stack[ptr - 1] = stack[ptr - 1] | stack[ptr];
                ptr--;
                break;
            case Op::BITWISE_AND:
                stack[ptr - 1] = stack[ptr - 1] & stack[ptr];
                ptr--;
                break;
            case Op::BITWISE_NOT:
                stack[ptr] = ~stack[ptr];
                break;
            case Op::PREV_INPUT_STATE_RAW:
                if (elem.input == NULL) {
                    elem.input = expr_input(stack[ptr], true, dry_run);
                }
                stack[ptr] = (elem.input != NULL) ? input_value(elem.input, PREV_STATE_OFFSET) * 1000 : 0;
                break;
            case Op::PREV_INPUT_STATE_BINARY:
                if (elem.input == NULL) {
                    elem.input = expr_input(stack[ptr], false, dry_run);
                }
                stack[ptr] = (elem.input != NULL) ? !!input_value(elem.input, PREV_STATE_OFFSET) * 1000 : 0;
                break;
            case Op::STORE: {
                int32_t reg_number = stack[ptr] / 1000 - 1;
                if (!dry_run && (reg_number >= 0) && (reg_number < (int32_t) registers.size())) {
                    registers[reg_number] = stack[ptr - 1];
                }
                ptr -= 2;
                break;
            }
            case Op::RECALL: {
                int32_t reg_number = stack[ptr] / 1000 - 1;
                stack[ptr] = ((reg_number >= 0) && (reg_number < (int32_t) registers.size())) ? registers[reg_number] : 0;
                break;
            }
            case Op::SQRT:
                if (stack[ptr] >= 0) {
                    stack[ptr] = sqrt(stack[ptr].val) * 31.622776601683793;
                }
                break;
            case Op::ATAN2:
                stack[ptr - 1] = atan2(stack[ptr - 1].val, stack[ptr].val) * 57295.779513;  // result in degrees
                ptr--;
                break;
            case Op::ROUND:
                stack[ptr] = stack[ptr] + 500;
                stack[ptr] = stack[ptr] - ((stack[ptr] % 1000) + 1000) % 1000;
                break;
            case Op::PORT:
                // A port_path(), or 1-15 as older configs had it (a hub port number).
                {
                    int32_t port = stack[ptr] / 1000;
                    port_register = ((port < 0) || (port > 0xFFFF)) ? 0 : ((port <= 15) ? legacy_hub_port_path(port) : port);
                }
                ptr--;
                break;
            case Op::DPAD:
                stack[ptr - 3] = 1000 * dpad(stack[ptr - 3], stack[ptr - 2], stack[ptr - 1], stack[ptr]);
                ptr -= 3;
                break;
            case Op::EOL:
                break;
            case Op::INPUT_STATE_FP32:
                if (elem.input == NULL) {
                    elem.input = expr_input(stack[ptr], true, dry_run);
                }
                stack[ptr] = (elem.input != NULL) ? 1000.0f * input_float(elem.input) : 0;
                break;
            case Op::PREV_INPUT_STATE_FP32:
                if (elem.input == NULL) {
                    elem.input = expr_input(stack[ptr], true, dry_run);
                }
                stack[ptr] = (elem.input != NULL) ? 1000.0f * input_float(elem.input, PREV_STATE_OFFSET) : 0;
                break;
            case Op::MIN:
                stack[ptr - 1] = stack[ptr - 1] < stack[ptr] ? stack[ptr - 1] : stack[ptr];
                ptr--;
                break;
            case Op::MAX:
                stack[ptr - 1] = stack[ptr - 1] > stack[ptr] ? stack[ptr - 1] : stack[ptr];
                ptr--;
                break;
            case Op::IFTE:
                stack[ptr - 2] = (stack[ptr - 2] != 0) ? stack[ptr - 1] : stack[ptr];
                ptr -= 2;
                break;
            case Op::DIV:
                if (stack[ptr] != 0) {
                    stack[ptr - 1] = (int64_t) 1000 * stack[ptr - 1] / stack[ptr];
                } else {
                    stack[ptr - 1] = 0;
                }
                ptr--;
                break;
            case Op::SWAP: {
                stack_value_t tmp = stack[ptr - 1];
                stack[ptr - 1] = stack[ptr];
                stack[ptr] = tmp;
                break;
            }
            case Op::MONITOR:
                // The value will show up *1000, but that's okay, we don't
                // want to lose the fractional part.
                if (monitor_enabled && !dry_run) {
                    uint8_t tlc = stack[ptr].tlc;
                    if (stack[ptr - 1] != monitor_state_get(tlc, stack[ptr])) {
                        if (monitor_usage(stack[ptr], stack[ptr - 1], 0, tlc)) {
                            monitor_state_set(tlc, stack[ptr], stack[ptr - 1]);
                        }
                    }
                }
                ptr -= 2;
                break;
            case Op::SIGN:
                stack[ptr] = (stack[ptr] > 0) ? 1000 : ((stack[ptr]) < 0 ? -1000 : 0);
                break;
            case Op::SUB:
                stack[ptr - 1] = stack[ptr - 1] - stack[ptr];
                ptr--;
                break;
            case Op::PRINT_IF:
                if (!dry_run && (stack[ptr] != 0)) {
                    printf("%ld\n", (long) stack[ptr - 1].val);
                }
                ptr -= 2;
                break;
            case Op::TIME_SEC:
                stack[++ptr] = now & 0x7fffffff;
                break;
            case Op::LT:
                stack[ptr - 1] = (stack[ptr - 1] < stack[ptr]) * 1000;
                ptr--;
                break;
            case Op::AND:
                stack[ptr - 1] = ((stack[ptr - 1] != 0) && (stack[ptr] != 0)) * 1000;
                ptr--;
                break;
            case Op::OR:
                stack[ptr - 1] = ((stack[ptr - 1] != 0) || (stack[ptr] != 0)) * 1000;
                ptr--;
                break;
            case Op::MACROQ:
                // a macro is playing or waiting to be played
                stack[++ptr] = (!macro_queue.empty() || !macro_stack.empty()) * 1000;
                break;
            case Op::PLUGGED_IN:
                stack[++ptr] = 1000 * any_device_on(port_register);
                break;
            case Op::INPUT_STATE:
                if (elem.input == NULL) {
                    elem.input = expr_input(stack[ptr], false, dry_run);
                }
                stack[ptr] = (elem.input != NULL) ? input_value(elem.input) * 1000 : 0;
                break;
            case Op::PREV_INPUT_STATE:
                if (elem.input == NULL) {
                    elem.input = expr_input(stack[ptr], false, dry_run);
                }
                stack[ptr] = (elem.input != NULL) ? input_value(elem.input, PREV_STATE_OFFSET) * 1000 : 0;
                break;
            case Op::DEADZONE: {
                int32_t x = stack[ptr - 2] / 1000 - 128;
                int32_t y = stack[ptr - 1] / 1000 - 128;
                int32_t radius = sqrt((x * x) + (y * y));
                int32_t deadzone_radius = stack[ptr] / 1000;
                if ((radius < deadzone_radius) || (radius * (128 - deadzone_radius) <= 0)) {
                    stack[ptr - 2] = 128000;
                    stack[ptr - 1] = 128000;
                } else {
                    stack[ptr - 2] = 128 + x * 128 * (radius - deadzone_radius) / (radius * (128 - deadzone_radius));
                    if (stack[ptr - 2] < 0) {
                        stack[ptr - 2] = 0;
                    }
                    if (stack[ptr - 2] > 255) {
                        stack[ptr - 2] = 255;
                    }
                    stack[ptr - 2] = stack[ptr - 2] * 1000;
                    stack[ptr - 1] = 128 + y * 128 * (radius - deadzone_radius) / (radius * (128 - deadzone_radius));
                    if (stack[ptr - 1] < 0) {
                        stack[ptr - 1] = 0;
                    }
                    if (stack[ptr - 1] > 255) {
                        stack[ptr - 1] = 255;
                    }
                    stack[ptr - 1] = stack[ptr - 1] * 1000;
                }
                ptr--;
                break;
            }
            case Op::DEADZONE2: {
                int32_t x = stack[ptr - 3] / 1000 - 128;
                int32_t y = stack[ptr - 2] / 1000 - 128;
                int32_t radius = sqrt((x * x) + (y * y));
                int32_t inner_deadzone_radius = stack[ptr - 1] / 1000;
                int32_t outer_deadzone = stack[ptr] / 1000;
                if ((radius < inner_deadzone_radius) || (radius * (128 - inner_deadzone_radius - outer_deadzone) <= 0)) {
                    stack[ptr - 3] = 128000;
                    stack[ptr - 2] = 128000;
                } else {
                    stack[ptr - 3] = 128 + x * 128 * (radius - inner_deadzone_radius) / (radius * (128 - inner_deadzone_radius - outer_deadzone));
                    if (stack[ptr - 3] < 0) {
                        stack[ptr - 3] = 0;
                    }
                    if (stack[ptr - 3] > 255) {
                        stack[ptr - 3] = 255;
                    }
                    stack[ptr - 3] = stack[ptr - 3] * 1000;
                    stack[ptr - 2] = 128 + y * 128 * (radius - inner_deadzone_radius) / (radius * (128 - inner_deadzone_radius - outer_deadzone));
                    if (stack[ptr - 2] < 0) {
                        stack[ptr - 2] = 0;
                    }
                    if (stack[ptr - 2] > 255) {
                        stack[ptr - 2] = 255;
                    }
                    stack[ptr - 2] = stack[ptr - 2] * 1000;
                }
                ptr -= 2;
                break;
            }
            default:
                printf("unknown op!\n");
                return 0;
        }
        if (debug) {
            for (int i = 0; i <= ptr; i++) {
                printf("0x%08lx ", (unsigned long) (uint32_t) stack[i].val);
            }
            printf("\n");
        }
    }
    if (ptr >= 0) {
        return stack[ptr];
    }
    return 0;
}

// Where a passthrough_t that leads its target writes the value (see PASSTHROUGH_OWN_*).
static out_usage_def_t passthrough_own_usage(const passthrough_t& passthrough) {
    switch (passthrough.flags & PASSTHROUGH_OWN_MASK) {
        case PASSTHROUGH_OWN_INPUT: {
            const packed_input_t& our_usage = our_inputs[passthrough.own_index];
            our_report_t& our_report = our_reports.begin()[passthrough.report & 0x0F];
            return (out_usage_def_t){
                .data = our_report.data(),
                .len = our_report.size,
                .size = our_usage.size,
                .bitpos = our_usage.bitpos,
            };
        }
        case PASSTHROUGH_OWN_ARRAY: {
            const usage_usage_def_t& array_usage = our_array_range_usages.begin()[passthrough.report >> 4];
            our_report_t& our_report = our_reports.begin()[passthrough.report & 0x0F];
            return (out_usage_def_t){
                .data = our_report.data(),
                .len = our_report.size,
                .size = array_usage.usage_def.size,
                .bitpos = array_usage.usage_def.bitpos,
                .array_count = (uint8_t) std::min<uint32_t>(array_usage.usage_def.count, 255),
                .array_index = (uint32_t) array_usage.usage_def.logical_minimum + passthrough.own_index,
            };
        }
        case PASSTHROUGH_OWN_DPAD:
            return (out_usage_def_t){
                .data = &dpad_state,
                .len = sizeof(dpad_state),
                .size = 1,
                .bitpos = (uint16_t) (((passthrough.target & 0xFFFF) - 1) & 0x03),
            };
    }
    return {};
}

// Adds to how much one of our relative inputs moves in this frame (* 1000).
static inline void accumulate(uint8_t tlc, uint32_t usage, int32_t value) {
    const packed_input_t* found = find_our_usage(tlc, usage);
    if ((found != NULL) && (found >= our_inputs) && (found < our_inputs + nour_inputs)) {
        accumulated[found - our_inputs] += value;
    }
}

// Adds to whatever mappings move it by in this frame. Scrolling is in lines, not in
// the fractions of them that we send when the host enables hi-res scrolling.
static void add_relative_macro_value(const macro_usage_t& item, const usage_def_t& our_usage) {
    int32_t value = item.value;
    if (((item.usage == V_SCROLL_USAGE) || (item.usage == H_SCROLL_USAGE)) &&
        (resolution_multiplier & resolution_multiplier_masks[item.usage == H_SCROLL_USAGE])) {
        value *= RESOLUTION_MULTIPLIER;
    }
    bool is_signed = our_usage.logical_minimum < 0;
    // Multiplied by 1000 it has to fit in 32 bits too.
    int32_t max = (1 << (std::min<uint8_t>(our_usage.size, 21) - is_signed)) - 1;
    accumulate(item.tlc, item.usage, std::clamp<int32_t>(value, is_signed ? -max : 0, max) * 1000);
}

// Moves our relative input i by whole units of what mappings accumulated for it
// (they add * 1000), what's left stays for the next frame. Out of line, so that it doesn't
// take registers from the rest of process_mapping().
static void __attribute__((noinline)) apply_accumulated(uint16_t i) {
    int32_t& accumulated_val = accumulated[i];
    const packed_input_t& our_usage = our_inputs[i];
    our_report_t* our_report = find_our_report(our_usage.report_id);
    if (our_report == nullptr) {
        return;
    }
    // XXX I don't think this is necessary now that we only do process_mapping once per frame (existing_val is always zero)
    int32_t existing_val = get_bits(our_report->data(), our_report->size, our_usage.bitpos, our_usage.size);
    if (our_usage.logical_minimum < 0) {
        if (existing_val & (1 << (our_usage.size - 1))) {
            existing_val |= 0xFFFFFFFF << our_usage.size;
        }
    }
    int32_t truncated = accumulated_val / 1000;
    accumulated_val -= truncated * 1000;
    if (truncated != 0) {
        int32_t new_val = existing_val + truncated;
        // More than fits (the boot mouse's X and Y are 8 bits) is lost rather than wrapping around.
        if (our_usage.logical_minimum < our_usage.logical_maximum) {
            new_val = std::clamp(new_val, our_usage.logical_minimum, our_usage.logical_maximum);
        }
        put_bits(our_report->data(), our_report->size, our_usage.bitpos, our_usage.size, new_val);
    }
}

// Writes an absolute target's value to where it goes.
static inline void write_target(const reverse_mapping_t& rev_map, int32_t value) {
    for (auto const& out_usage_def : rev_map.our_usages()) {
        if (out_usage_def.array_count == 0) {
            uint32_t effective_value = value;
            if ((out_usage_def.size < 32) && (effective_value > ((1u << out_usage_def.size) - 1))) {
                effective_value = (1u << out_usage_def.size) - 1;
            }
            put_bits(out_usage_def.data, out_usage_def.len, out_usage_def.bitpos, out_usage_def.size, effective_value);
        } else {  // array range
            for (int i = 0; i < out_usage_def.array_count; i++) {
                int32_t existing_val = get_bits(out_usage_def.data, out_usage_def.len, out_usage_def.bitpos + i * out_usage_def.size, out_usage_def.size);
                // theoretically zero could be a valid index, but let's ignore that for now
                if (existing_val == 0) {
                    put_bits(out_usage_def.data, out_usage_def.len, out_usage_def.bitpos + i * out_usage_def.size, out_usage_def.size, out_usage_def.array_index);
                    break;
                }
            }
            // we don't do RollOver
        }
    }
}

// process_mapping()'s get_time(), for scrolling. Not passed down: the target loop runs out of
// registers as it is, a 64-bit argument costs it for every target.
static uint64_t frame_time;

// What one source adds to a relative target in this frame.
__attribute__((always_inline)) static inline void relative_source(const map_source_t& map_source, uint32_t target, int32_t* accumulated_val) {
    if (!has_input(map_source.input)) {
        return;
    }
    int32_t value = 0;
    if (map_source.sticky) {
        value = !!(input_value(map_source.input) & map_source.layer_mask) * map_source.scaling;
    } else {
        if (layer_state_mask & map_source.layer_mask) {
            value = input_value(map_source.input);
            if (map_source.is_binary) {
                value = !!value;
            } else {
                // A stick at rest doesn't move the mouse.
                value -= map_source.input->neutral;
            }
            value *= map_source.scaling;
            if (map_source.value_x1000) {
                value /= 1000;
            }
        }
    }
    if (value != 0) {
        if (target == V_SCROLL_USAGE || target == H_SCROLL_USAGE) {
            *accumulated_val += handle_scroll(target, value * RESOLUTION_MULTIPLIER, frame_time);
        } else {
            *accumulated_val += value;
        }
    }
}

// What one source adds to an absolute target's value.
__attribute__((always_inline)) static inline void absolute_source(const map_source_t& map_source, const reverse_mapping_t& rev_map, bool register_target, int32_t& value) {
    if (!has_input(map_source.input)) {
        return;
    }
    int32_t input = input_value(map_source.input);
    if (map_source.sticky) {
        if (input & map_source.layer_mask) {
            value += 1 * map_source.scaling / 1000 - rev_map.default_value;
        }
    } else {
        if ((layer_state_mask & map_source.layer_mask)) {
            if (map_source.is_relative && !register_target) {
                if (input * map_source.scaling > 0) {
                    value += 1;
                }
            } else {
                if ((input != 0) || (rev_map.default_value != 0)) {
                    int32_t candidate = input;
                    if (map_source.is_binary) {
                        candidate = !!candidate;
                    }
                    if ((candidate != 0) || !map_source.is_binary) {
                        // A button gives the scaling as its value when it's pressed. For other inputs
                        // the scaling applies to how far they are from neutral, so that for a
                        // stick it changes the sensitivity (and a negative one inverts it).
                        int32_t neutral = map_source.is_binary ? 0 : map_source.input->neutral;
                        candidate = (int64_t) (candidate - neutral) * map_source.scaling / 1000 + neutral;
                        if (map_source.value_x1000) {
                            candidate /= 1000;
                        }
                        if (candidate != rev_map.default_value) {
                            value += candidate - rev_map.default_value;
                        }
                    }
                }
            }
        }
    }
}

// A passthrough_t as a source (the rest stays as it was made: scaling 1000, no
// tap/hold/sticky). Never a scroll axis's, so its partial scrolling state isn't used.
static map_source_t passthrough_as_source = {};

static inline map_source_t& passthrough_source(const passthrough_t& passthrough) {
    passthrough_as_source.usage = passthrough.target;
    passthrough_as_source.is_relative = (passthrough.flags & PASSTHROUGH_SOURCE_RELATIVE) != 0;
    passthrough_as_source.is_binary = (passthrough.flags & PASSTHROUGH_SOURCE_BINARY) != 0;
    passthrough_as_source.layer_mask = passthrough.layer_mask;
    passthrough_as_source.input = input_lists.list_at(passthrough.list);
    return passthrough_as_source;
}

// A target's value in this frame, from its sources and the passthrough ones in
// [passthrough, passthrough_end), written to where it goes. Runs for every target
// in every frame, so it's inlined and the loops over sources are plain ones.
__attribute__((always_inline)) static inline void process_target(reverse_mapping_t& rev_map, const passthrough_t* passthrough, const passthrough_t* passthrough_end) {
    uint32_t target = rev_map.target;
    bool register_target = is_ours(target, rev_map.target_tlc, REGISTER_USAGE_PAGE);
    if (rev_map.is_relative) {
        // A relative target is always one of our inputs.
        int32_t* accumulated_val = &accumulated[rev_map.our_input];
        for (auto& map_source : rev_map.sources()) {
            relative_source(map_source, target, accumulated_val);
        }
        for (; passthrough != passthrough_end; passthrough++) {
            relative_source(passthrough_source(*passthrough), target, accumulated_val);
        }
        return;
    }
    int32_t value = rev_map.default_value;
    for (auto const& map_source : rev_map.sources()) {
        absolute_source(map_source, rev_map, register_target, value);
    }
    for (; passthrough != passthrough_end; passthrough++) {
        absolute_source(passthrough_source(*passthrough), rev_map, register_target, value);
    }
    if (is_ours(target, rev_map.target_tlc, ACTION_USAGE_PAGE)) {
        bool active = (value != rev_map.default_value);
        switch (target & 0xFFFF) {
            case UNLOCK_CONFIG_ACTION:
                if (active && !config_interface_enabled) {
                    reboot_unlocked();
                }
                break;
            case RESET_ACTION:
                if (active && reset_armed) {
                    reset_device();
                }
                reset_armed = !active;
                break;
        }
        return;
    }
    // we don't currently have any absolute usages that can be negative
    if ((value < 0) && !register_target) {
        value = 0;
    }
    if (register_target) {
        value *= 1000;
    }
    if (((value != rev_map.default_value) || register_target) && !(rev_map.to_devices && device_outputs_moved)) {
        write_target(rev_map, value);
    }
}

// Every target's value in this frame (see process_target()). A function of its own, called
// once per frame, so that the compiler fits its registers to this loop alone: as part of
// process_mapping() it's slower.
static void __attribute__((noinline)) process_targets() {
    // What a target with no reverse mapping would have, from its first passthrough_t.
    auto leader_rev_map = [](const passthrough_t& leader) {
        return (reverse_mapping_t){
            .target = leader.target,
            .default_value = leader.default_value,
            .is_relative = (leader.flags & PASSTHROUGH_TARGET_RELATIVE) != 0,
            .has_own_usage = (leader.flags & PASSTHROUGH_OWN_MASK) != PASSTHROUGH_OWN_NONE,
            .to_devices = (leader.flags & PASSTHROUGH_TO_DEVICES) != 0,
            .target_tlc = leader.target_tlc,
            .our_input = (uint8_t) leader.own_index,
            .ndevice_usages = leader.ndevice_usages,
            .own_usage = passthrough_own_usage(leader),
            .first_device_usage = device_out_usages.data() + leader.first_device_usage,
        };
    };
    // Most targets: one passthrough source and nothing else. What process_target() does
    // for them, without building a reverse mapping unless there's a value to write. It's
    // never one of our own pages or a scroll axis (see passthrough_needs_reverse_mapping()),
    // and the source's scaling is 1000.
    auto process_lone_passthrough = [&](const passthrough_t& passthrough) {
        const input_list_t* input = input_lists.list_at(passthrough.list);
        if (!has_input(input) || !(layer_state_mask & passthrough.layer_mask)) {
            return;  // the value stays at the default, nothing to write
        }
        int32_t input_val = input_value(input);
        bool binary = (passthrough.flags & PASSTHROUGH_SOURCE_BINARY) != 0;
        if (passthrough.flags & PASSTHROUGH_TARGET_RELATIVE) {
            int32_t value = (binary ? !!input_val : input_val - input->neutral) * 1000;
            if (value != 0) {
                accumulated[passthrough.own_index] += value;  // a relative target is always one of our inputs
            }
            return;
        }
        int32_t value = passthrough.default_value;
        if (passthrough.flags & PASSTHROUGH_SOURCE_RELATIVE) {
            if (input_val * 1000 > 0) {
                value += 1;
            }
        } else if ((input_val != 0) || (passthrough.default_value != 0)) {
            // With a scaling of 1000 the value is the input itself.
            int32_t candidate = binary ? !!input_val : input_val;
            if (((candidate != 0) || !binary) && (candidate != passthrough.default_value)) {
                value += candidate - passthrough.default_value;
            }
        }
        if (value < 0) {
            value = 0;
        }
        if ((value != passthrough.default_value) && !((passthrough.flags & PASSTHROUGH_TO_DEVICES) && device_outputs_moved)) {
            write_target(leader_rev_map(passthrough), value);
        }
    };
    // In target order: the lone passthrough targets (each one's passthrough_t start with a
    // PASSTHROUGH_LEADS) up to a reverse mapping's first_passthrough, then the reverse
    // mapping with its own passthrough sources, which go on until the next leader or the
    // next reverse mapping's first_passthrough. Targets with several passthrough sources and
    // no reverse mapping get one made from their first passthrough_t.
    const passthrough_t* passthrough = passthroughs.begin();
    auto lone_targets_until = [&](const passthrough_t* limit) {
        while (passthrough < limit) {
            const passthrough_t* end = passthrough + 1;
            while ((end < limit) && !(end->flags & PASSTHROUGH_LEADS)) {
                end++;
            }
            if (end == passthrough + 1) {
                process_lone_passthrough(*passthrough);
            } else {
                reverse_mapping_t leader_map = leader_rev_map(*passthrough);
                process_target(leader_map, passthrough, end);
            }
            passthrough = end;
        }
    };
    const size_t nreverse_mappings = reverse_mapping.size();
    for (size_t r = 0; r < nreverse_mappings; r++) {
        reverse_mapping_t& rev_map = reverse_mapping[r];
        const passthrough_t* first = passthroughs.begin() + rev_map.first_passthrough;
        if (passthrough < first) {
            lone_targets_until(first);
        }
        if (rev_map.has_passthroughs) {
            const passthrough_t* limit = (r + 1 < nreverse_mappings) ? passthroughs.begin() + reverse_mapping[r + 1].first_passthrough : passthroughs.end();
            const passthrough_t* end = passthrough;
            while ((end < limit) && !(end->flags & PASSTHROUGH_LEADS)) {
                end++;
            }
            process_target(rev_map, passthrough, end);
            passthrough = end;
        } else {
            // Its own copy of the code, without the loop over passthrough sources.
            process_target(rev_map, nullptr, nullptr);
        }
    }
    lone_targets_until(passthroughs.end());
}

void process_mapping() {
    if (suspended) {
        return;
    }

    uint64_t now = get_time();
    frame_counter++;

    for (auto& tap_hold : tap_hold_usages) {
        int32_t current = mapping_value(tap_hold.input);
        int32_t previous = mapping_value(tap_hold.input, PREV_STATE_OFFSET);
        if ((current != 0) && (previous == 0)) {
            tap_hold.pressed_at = now;
        }
        *tap_hold.tap_state = (current == 0) && (previous != 0) && (now - tap_hold.pressed_at < tap_hold_threshold);
        *tap_hold.hold_state = (current != 0) && (now - tap_hold.pressed_at >= tap_hold_threshold);
        *tap_hold.tap_or_hold_state = *tap_hold.tap_state || *tap_hold.hold_state;
    }

    for (auto const& sticky : sticky_usages) {
        if ((layer_state_mask & sticky.layer_mask) && pressed(sticky.trigger)) {
            *sticky.sticky_state ^= (layer_state_mask & sticky.layer_mask);
        }
    }

    // A layer activated by a sticky mapping is deactivated when the user presses
    // the button again (the mapping isn't on the layer it activates, so the toggle
    // above doesn't see it).
    for (auto const& reset : sticky_layer_resets) {
        if (pressed(reset.trigger) &&
            (*reset.sticky_state & reset.layer_mask) &&
            (layer_state_mask & (1 << reset.layer))) {
            *reset.sticky_state &= ~reset.layer_mask;
        }
    }

    uint8_t new_layer_state_mask = 0;
    for (auto const& rev_map : reverse_mapping_layers) {
        uint16_t i = rev_map.target & 0xFFFF;
        for (auto const& map_source : rev_map.sources()) {
            // Sticky mapping works even if it's not present on the currently active layers.
            if (map_source.sticky
                    ? (mapping_value(map_source.input) & map_source.layer_mask)
                    : ((map_source.layer_mask & layer_state_mask) && mapping_value(map_source.input))) {
                new_layer_state_mask |= 1 << i;
            }
        }
    }

    // if no layer is active then layer 0 is active
    if (new_layer_state_mask == 0) {
        new_layer_state_mask = 1;
    }

    layer_state_mask = new_layer_state_mask;

    // evaluate all expressions
    // XXX should we do this before or after tap-hold/sticky/layer logic?
    port_register = 0;
    for (uint16_t i = 0; i < expressions.size(); i++) {
        int32_t result = eval_expr(i, frame_counter, false);
        int32_t* state_ptr = get_state_ptr(EXPR_USAGE_PAGE | (i + 1), 0);
        if (state_ptr != NULL) {
            *state_ptr = result;
        }
    }

    for (auto const& reg_ptr : register_ptrs) {
        *reg_ptr.state_ptr = *reg_ptr.register_ptr;
    }

    // queue triggered macros
    // Repeating macros go in the queue again when everything in it is done. If several
    // are triggered, they all do, so that they take turns.
    bool queue_repeating = macro_queue.empty() && macro_stack.empty();
    my_mutex_enter(MutexId::MACROS);
    for (auto const& rev_map : reverse_mapping_macros) {
        uint16_t macro_idx = (rev_map.target & 0xFFFF) - 1;
        if (macro_idx >= macros.size()) {
            continue;
        }
        macro_t const& macro = macros[macro_idx];
        if (!macro.valid || macro.empty()) {
            continue;
        }
        for (auto const& map_source : rev_map.sources()) {
            if (!(layer_state_mask & map_source.layer_mask)) {
                continue;
            }
            if (macro.repeating ? (queue_repeating && macro_source_active(map_source)) : macro_source_pressed(map_source)) {
                if (!macro_queue.push(macro_idx)) {
                    printf("macro queue full\n");
                }
                if (macro.repeating) {
                    break;
                }
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);

    memcpy(input_state + PREV_STATE_OFFSET, input_state, used_state_slots * sizeof(input_state[0]));
    digipot_state[0] = 128;
    digipot_state[1] = 128;
    digipot_state[2] = 128;
    digipot_state[3] = 128;
    digipot_state[4] = 0;
    digipot_state[5] = 0;
    dpad_state = 0;

    frame_time = now;
    process_targets();

    // execute queued macros
    my_mutex_enter(MutexId::MACROS);
    // The config can change before set_mapping_from_config() clears these.
    for (auto const& frame : macro_stack) {
        if ((frame.macro >= macros.size()) || (frame.entry >= macros[frame.macro].entries.size())) {
            macro_stack.clear();
            break;
        }
    }
    while (macro_stack.empty() && !macro_queue.empty()) {
        uint16_t macro_idx = macro_queue.front();
        macro_queue.pop();
        if ((macro_idx < macros.size()) && macros[macro_idx].valid) {
            macro_stack.push_back((macro_frame_t){ .macro = macro_idx, .entry = 0 });
            enter_macro_step();
        }
    }
    if (!macro_stack.empty()) {
        for (auto const& frame : macro_stack) {
            for (auto const& item : macros[frame.macro].entries[frame.entry]) {
                uint32_t usage = item.usage;
                if (is_ours(usage, item.tlc, MACRO_USAGE_PAGE)) {
                    continue;  // played by the frames after this one
                }
                if (is_ours(usage, item.tlc, GPIO_USAGE_PAGE)) {
                    put_bits(gpio_out_state, sizeof(gpio_out_state), (uint16_t) (usage & 0xFFFF), 1, item.value != 0);
                } else if (is_ours(usage, item.tlc, DPAD_USAGE_PAGE) && have_dpad) {
                    put_bits(&dpad_state, sizeof(dpad_state), (uint16_t) (usage & 0xFFFF) - 1, 1, item.value != 0);
                } else {
                    const usage_usage_def_t* array_usage = find_our_array_usage(item.tlc, usage);
                    if (array_usage != NULL) {
                        our_report_t* our_report = find_our_report(array_usage->usage_def.report_id);
                        // keys can be pressed, but zero doesn't release one that a mapping pressed
                        for (unsigned int i = 0; (our_report != nullptr) && (item.value != 0) && (i < array_usage->usage_def.count); i++) {
                            int32_t existing_val = get_bits(our_report->data(), our_report->size, array_usage->usage_def.bitpos + i * array_usage->usage_def.size, array_usage->usage_def.size);
                            // theoretically zero could be a valid index, but let's ignore that for now
                            if (existing_val == 0) {
                                put_bits(our_report->data(), our_report->size, array_usage->usage_def.bitpos + i * array_usage->usage_def.size, array_usage->usage_def.size, array_usage->usage_def.logical_minimum + usage - array_usage->usage);
                                break;
                            }
                        }
                        // we don't do RollOver
                    } else {
                        const packed_input_t* found = find_our_usage(item.tlc, usage);
                        if (found != NULL) {
                            const usage_def_t our_usage = unpack_input(*found);
                            our_report_t* our_report = find_our_report(our_usage.report_id);
                            if (our_usage.is_relative) {
                                if (!frame.started) {
                                    add_relative_macro_value(item, our_usage);
                                }
                            } else if (our_report != nullptr) {
                                // Like with mappings, no negative values.
                                int32_t max = (our_usage.size < 24) ? ((1 << our_usage.size) - 1) : MACRO_VALUE_MAX;
                                put_bits(our_report->data(), our_report->size, our_usage.bitpos, our_usage.size, std::clamp<int32_t>(item.value, 0, max));
                            }
                        }
                    }
                }
            }
        }
        for (auto& frame : macro_stack) {
            frame.started = true;
        }
        if (macro_stack.back().duration_left > 0) {
            macro_stack.back().duration_left--;
        } else {
            if (or_items == 0) {
                macro_stack.back().entry++;
                enter_macro_step();
            }
        }
    }
    my_mutex_exit(MutexId::MACROS);

    if (have_dpad) {
        uint8_t dpad_val = dpad_table[dpad_state];
        our_report_t* our_report = find_our_report(our_dpad_usage.report_id);
        if (our_report != nullptr) {
            put_bits(our_report->data(), our_report->size, our_dpad_usage.bitpos, our_dpad_usage.size, dpad_val);
        }
    }

    for (auto state : relative_usages) {
        *state = 0;
    }

    for (uint16_t word = 0; word < (nour_inputs + 31) / 32; word++) {
        for (uint32_t bits = our_relative_inputs[word]; bits != 0; bits &= bits - 1) {
            uint16_t i = word * 32 + __builtin_ctz(bits);
            if (accumulated[i] != 0) {
                apply_accumulated(i);
            }
        }
    }

    for (auto const& our_report : our_reports) {  // XXX what order should we go in? maybe keyboard first so that mappings to ctrl-left click work as expected?
        uint8_t report_id = our_report.id;
        uint8_t* report = our_report.data();
        if (our_descriptor->sanitize_report != nullptr) {
            our_descriptor->sanitize_report(report_id, report, our_report.size);
        }
        if (needs_to_be_sent(our_report)) {
            if (or_items == OR_BUFSIZE) {
                printf("overflow!\n");
                break;
            }
            uint8_t prev = (or_tail + OR_BUFSIZE - 1) % OR_BUFSIZE;
            if ((or_items > 0) &&
                (outgoing_reports[prev][0] == report_id) &&
                !differ_on_absolute(outgoing_reports[prev] + 1, report, our_report)) {
                aggregate_relative(outgoing_reports[prev] + 1, report, our_report);
            } else {
                outgoing_reports[or_tail][0] = report_id;
                memcpy(outgoing_reports[or_tail] + 1, report, our_report.size);
                memcpy(our_report.prev(), report, our_report.size);
                or_tail = (or_tail + 1) % OR_BUFSIZE;
                or_items++;
            }
        }
        if (our_descriptor->clear_report != nullptr) {
            our_descriptor->clear_report(report, report_id, our_report.size);
        } else {
            memset(report, 0, our_report.size);
        }
    }

    // Until the device rebuild, what mappings would write to devices' outputs is wrong.
    for (uint8_t i = 0; (i < nout_reports) && !device_outputs_moved; i++) {
        // XXX we assume everything is absolute
        const out_report_t& out_report = out_reports[i];
        uint8_t* report = out_report_data(out_report);
        if (memcmp(report, out_report_prev(out_report), out_report.size)) {
            queue_out_report(out_report.interface, out_report.report_id, report, out_report.size);
            memcpy(out_report_prev(out_report), report, out_report.size);
        }
        memset(report, 0, out_report.size);
    }

    processing_time += get_time() - now;
}

bool send_report(send_report_t do_send_report) {
    if (suspended || (or_items == 0)) {
        return false;
    }

    uint8_t report_id = outgoing_reports[or_head][0];

    bool sent = false;
    our_report_t* our_report = find_our_report(report_id);
    if ((our_report != nullptr) && our_descriptor_matches_config()) {
        sent = do_send_report(0, outgoing_reports[or_head], our_report->size + 1);
    }

    // XXX even if not sent?
    or_head = (or_head + 1) % OR_BUFSIZE;
    or_items--;

    reports_sent++;

    return sent;
}

bool send_monitor_report(send_report_t do_send_report) {
    if ((monitor_bytes_queued == 0) || suspended) {
        return false;
    }

    bool sent = do_send_report(1, (uint8_t*) &monitor_report[monitor_report_idx], sizeof(monitor_report_t));

    monitor_report_idx = (monitor_report_idx + 1) % 2;
    memset(&(monitor_report[monitor_report_idx].items), 0, sizeof(monitor_report[0].items));
    monitor_bytes_queued = 0;
    monitor_prev_port = 0;
    monitor_prev_page = 0;
    monitor_prev_tlc = 0;

    return sent;
}

static uint8_t* put_varint(uint8_t* ptr, uint32_t value) {
    while (value >= 0x80) {
        *ptr++ = value | 0x80;
        value >>= 7;
    }
    *ptr++ = value;
    return ptr;
}

// Returns false if the monitor report is full. Callers only record a value as
// reported if it was queued, so that a change that didn't fit gets sent later.
bool monitor_usage(uint32_t usage, int32_t value, uint16_t port, uint8_t tlc) {
    uint16_t page = usage >> 16;
    tlc = canonical_tlc(usage, tlc);

    uint8_t item[MONITOR_MAX_ITEM_SIZE];
    uint8_t* ptr = item + 1;
    item[0] = (value == 0) ? MONITOR_VALUE_0 : ((value == 1) ? MONITOR_VALUE_1 : MONITOR_VALUE_FOLLOWS);
    if (port != monitor_prev_port) {
        item[0] |= MONITOR_HAS_PORT;
        ptr = put_varint(ptr, port);
    }
    if (tlc != monitor_prev_tlc) {
        item[0] |= MONITOR_HAS_TLC;
        ptr = put_varint(ptr, tlc_usage(tlc) >> 16);
        ptr = put_varint(ptr, tlc_usage(tlc) & 0xFFFF);
    }
    if (page != monitor_prev_page) {
        item[0] |= MONITOR_HAS_PAGE;
        ptr = put_varint(ptr, page);
    }
    ptr = put_varint(ptr, usage & 0xFFFF);
    if ((item[0] & MONITOR_VALUE_MASK) == MONITOR_VALUE_FOLLOWS) {
        ptr = put_varint(ptr, ((uint32_t) value << 1) ^ (uint32_t) (value >> 31));
    }

    uint8_t size = ptr - item;
    if (size > sizeof(monitor_report[0].items) - monitor_bytes_queued) {
        return false;
    }
    memcpy(monitor_report[monitor_report_idx].items + monitor_bytes_queued, item, size);
    monitor_bytes_queued += size;
    monitor_prev_port = port;
    monitor_prev_page = page;
    monitor_prev_tlc = tlc;
    return true;
}

inline void read_input(const uint8_t* report, int len, const packed_input_t& their_usage, const used_input_t& used) {
    int32_t value = 0;
    bool is_array = (their_usage.flags & DEVICE_INPUT_ARRAY) != 0;
    if (is_array) {
        bool masked = (their_usage.flags & DEVICE_INPUT_INDEX_MASK) != 0;
        for (unsigned int i = 0; i < their_usage.count; i++) {
            uint32_t bits = get_bits(report, len, their_usage.bitpos + i * their_usage.size, their_usage.size);
            if ((!masked && (bits == their_usage.index)) ||
                (masked && (their_usage.index & (1 << bits)))) {
                value = 1;
                break;
            }
        }
    } else {
        value = get_bits(report, len, their_usage.bitpos, their_usage.size);
        if ((their_usage.logical_minimum < 0) || (their_usage.logical_maximum < 0)) {
            if (value & (1 << (their_usage.size - 1))) {
                value |= 0xFFFFFFFF << their_usage.size;
            }
        }
    }

    if (their_usage.flags & DEVICE_INPUT_RELATIVE) {
        if (used.state != NULL) {
            *(used.state) += value;
        }
    } else if ((their_usage.size == 1) || is_array) {
        if (used.state != NULL) {
            *(used.state) = value;
        }
    } else {
        if (used.state != NULL) {
            if (used.flags & USED_INPUT_SCALED) {
                *(used.state) = (int64_t) (value - their_usage.logical_minimum) * 255 / (their_usage.logical_maximum - their_usage.logical_minimum);  // XXX
            } else {
                *(used.state) = value;
            }
        }
        if (used.raw_state != NULL) {
            *(used.raw_state) = value;
        }
    }
}

inline void read_input_range(const uint8_t* report, int len, const packed_input_t& their_usage, span_t<const range_state_t> range_states) {
    // is_array and !is_relative is implied
    // Negative array indexes aren't supported (we'd have to sign-extend bits).
    if (their_usage.logical_minimum < 0) {
        return;
    }
    uint32_t logical_minimum = their_usage.logical_minimum;
    uint32_t source_usage = their_usage.usage;
    for (unsigned int i = 0; i < their_usage.count; i++) {
        uint32_t bits = get_bits(report, len, their_usage.bitpos + i * their_usage.size, their_usage.size);
        if ((bits >= logical_minimum) &&
            (bits <= logical_minimum + their_usage.range - 1)) {
            uint32_t actual_usage = source_usage + bits - logical_minimum;
            auto search = std::lower_bound(range_states.begin(), range_states.end(), actual_usage,
                [](const range_state_t& a, uint32_t usage) { return a.usage < usage; });
            if ((search != range_states.end()) && (search->usage == actual_usage)) {
                *(search->state) = 1;
            }
        }
    }
}

inline void monitor_read_input(const uint8_t* report, int len, uint32_t source_usage, const usage_def_t& their_usage, uint8_t interface_idx, uint16_t port) {
    int32_t value = 0;
    if (their_usage.is_array) {
        for (unsigned int i = 0; i < their_usage.count; i++) {
            uint32_t bits = get_bits(report, len, their_usage.bitpos + i * their_usage.size, their_usage.size);
            if (((their_usage.index_mask == 0) && (bits == their_usage.index)) ||
                (their_usage.index_mask & (1 << bits))) {
                value = 1;
                break;
            }
        }
    } else {
        value = get_bits(report, len, their_usage.bitpos, their_usage.size);
        if ((their_usage.logical_minimum < 0) || (their_usage.logical_maximum < 0)) {
            if (value & (1 << (their_usage.size - 1))) {
                value |= 0xFFFFFFFF << their_usage.size;
            }
        }
    }

    // monitor_states holds the last value we reported. It's only updated
    // when the value was actually queued, so changes that didn't fit get
    // retried. Relative values are sent as they came in the report or not at
    // all (adding them up would misrepresent what the device sends).
    if (their_usage.is_relative) {
        if (value != 0) {
            monitor_usage(source_usage, value, port, their_usage.tlc);
        }
    } else {
        if ((their_usage.size == 1) || their_usage.is_array) {
            int32_t reported = monitor_state_get(their_usage.tlc, source_usage);
            if (value != (1 & (reported >> interface_idx))) {
                if (monitor_usage(source_usage, value, port, their_usage.tlc)) {
                    if (value) {
                        monitor_state_set(their_usage.tlc, source_usage, reported | (1 << interface_idx));
                    } else {
                        monitor_state_set(their_usage.tlc, source_usage, reported & ~(1 << interface_idx));
                    }
                }
            }
        } else {
            if (value != monitor_state_get(their_usage.tlc, source_usage)) {
                if (monitor_usage(source_usage, value, port, their_usage.tlc)) {
                    monitor_state_set(their_usage.tlc, source_usage, value);
                }
            }
        }
    }
}

inline void monitor_read_input_range(const uint8_t* report, int len, uint32_t source_usage, const usage_def_t& their_usage, uint8_t interface_idx, uint16_t port) {
    // is_array and !is_relative is implied
    // Negative array indexes aren't supported (we'd have to sign-extend bits).
    if (their_usage.logical_minimum < 0) {
        return;
    }
    uint32_t logical_minimum = their_usage.logical_minimum;
    for (unsigned int i = 0; i < their_usage.count; i++) {
        uint32_t bits = get_bits(report, len, their_usage.bitpos + i * their_usage.size, their_usage.size);
        if ((bits >= logical_minimum) &&
            (bits <= logical_minimum + their_usage.usage_maximum - source_usage)) {
            uint32_t actual_usage = source_usage + bits - logical_minimum;
            // for array range inputs, "key-up" events (value=0) don't show up in the monitor
            if (monitor_enabled && ((actual_usage & 0xFFFF) != 0)) {
                monitor_usage(actual_usage, 1, port, their_usage.tlc);
            }
        }
    }
}

void handle_received_report(const uint8_t* report, int len, uint16_t interface, uint8_t external_report_id) {
    if (our_descriptor->handle_received_report != nullptr) {
        our_descriptor->handle_received_report(report, len, interface, external_report_id);
    }
}

static const report_inputs_t* find_report_inputs(uint16_t interface, uint8_t report_id) {
    uint32_t key = (interface << 8) | report_id;
    auto search = std::lower_bound(report_inputs.begin(), report_inputs.end(), key, [](const report_inputs_t& a, uint32_t key) {
        return (uint32_t) ((a.interface << 8) | a.report_id) < key;
    });
    if ((search != report_inputs.end()) && (search->interface == interface) && (search->report_id == report_id)) {
        return &*search;
    }
    return NULL;
}

static inline bool is_rollover(const uint8_t* report, int len, const report_inputs_t& inputs) {
    for (uint16_t r = inputs.first_rollover; r < inputs.first_rollover + inputs.nrollovers; r++) {
        auto const& usage_def = rollover_usages[r];
        if (usage_def.is_array) {
            for (unsigned int i = 0; i < usage_def.count; i++) {
                if (get_bits(report, len, usage_def.bitpos + i * usage_def.size, usage_def.size) == usage_def.index) {
                    return true;
                }
            }
        } else {
            if (get_bits(report, len, usage_def.bitpos, usage_def.size) != 0) {
                return true;
            }
        }
    }

    return false;
}

void do_handle_received_report(const uint8_t* report, int len, uint16_t interface, uint8_t external_report_id) {
    if (len == 0) {
        return;
    }

    reports_received++;

    my_mutex_enter(MutexId::THEIR_USAGES);

    uint8_t report_id = 0;
    const interface_info_t* info = find_interface(interface);
    // The host's reports to us don't come from a device, there's no interface_info_t for them.
    bool has_report_id = (info != NULL) ? info->has_report_id : ((interface == OUR_OUT_INTERFACE) && our_out_has_report_id);
    if (has_report_id) {
        if (external_report_id != 0) {
            report_id = external_report_id;
        } else {
            report_id = report[0];
            report++;
            len--;
        }
    }

    uint8_t interface_idx = (info != NULL) ? (info - interfaces) : 0;
    uint16_t port = (info != NULL) ? info->port : 0;

    const report_inputs_t* inputs = find_report_inputs(interface, report_id);
    if ((inputs != NULL) && !is_rollover(report, len, *inputs)) {
        span_t<const range_state_t> report_range_states = { range_states.data() + inputs->first_range, range_states.data() + inputs->first_range + inputs->nranges };
        for (auto const& range_state : report_range_states) {
            *(range_state.state) = 0;
        }

        // Until we make these again, an interface that's gone has no inputs.
        device_inputs_t interface_inputs = device_inputs(interface);
        for (uint16_t u = inputs->first_used; u < inputs->first_used + inputs->nused; u++) {
            auto const& used = used_inputs[u];
            if (used.offset >= interface_inputs.size()) {
                continue;
            }
            auto const& their = interface_inputs.first[used.offset];
            if (their.range == 0) {
                read_input(report, len, their, used);
            } else {
                read_input_range(report, len, their, report_range_states);
            }
        }
    }

    if (monitor_enabled) {
        // The monitor report only has room for so many inputs. Buttons go first so
        // that inputs that change all the time (noisy sticks, gyros) can't crowd
        // them out. The rest take turns: we start at a different place each time.
        device_inputs_t inputs = device_inputs(interface, report_id);
        auto is_button = [](usage_def_t const& usage_def) {
            return !usage_def.is_relative && ((usage_def.size == 1) || usage_def.is_array);
        };
        auto monitor_one = [&](uint32_t their_usage, usage_def_t const& their_usage_def) {
            if (their_usage_def.usage_maximum == 0) {
                monitor_read_input(report, len, their_usage, their_usage_def, interface_idx, port);
            } else {
                monitor_read_input_range(report, len, their_usage, their_usage_def, interface_idx, port);
            }
        };

        for (auto const& input : inputs) {
            usage_def_t their_usage_def = unpack_input(input);
            if (is_button(their_usage_def)) {
                monitor_one(input.usage, their_usage_def);
            }
        }

        uint16_t n = inputs.size();
        uint16_t start = (n > 0) ? (monitor_rotation++ % n) : 0;
        uint16_t i = 0;
        for (auto const& input : inputs) {
            usage_def_t their_usage_def = unpack_input(input);
            if ((i++ >= start) && !is_button(their_usage_def)) {
                monitor_one(input.usage, their_usage_def);
            }
        }
        i = 0;
        for (auto const& input : inputs) {
            if (i++ >= start) {
                break;
            }
            usage_def_t their_usage_def = unpack_input(input);
            if (!is_button(their_usage_def)) {
                monitor_one(input.usage, their_usage_def);
            }
        }
    }

    my_mutex_exit(MutexId::THEIR_USAGES);
}

static void set_midi_input_state(uint8_t dev_addr, uint32_t usage, bool raw, int32_t value) {
    uint64_t key = interface_state_key(midi_interface(dev_addr), usage, raw);
    auto search = std::lower_bound(midi_states.begin(), midi_states.end(), key, [](const midi_state_t& a, uint64_t key) { return a.key < key; });
    if ((search != midi_states.end()) && (search->key == key)) {
        *(search->state) = value;
    }
}

void handle_received_midi(uint8_t dev_addr, uint8_t* midi_msg) {
    uint16_t port = 0;
    for (auto const& midi_device : midi_devices) {
        if (midi_device.dev_addr == dev_addr) {
            port = midi_device.port;
        }
    }
    uint32_t usage = 0;
    int32_t raw_val = 0;
    int32_t scaled_val = 0;
    // ignore cable number and CIN
    switch (midi_msg[1] & 0xF0) {
        case 0x80:  // note off
            usage = MIDI_USAGE_PAGE | ((midi_msg[1] | 0x10) << 8) | midi_msg[2];
            raw_val = 0;  // note off velocity not exposed
            scaled_val = 0;
            break;
        case 0x90:  // note on
        case 0xA0:  // polyphonic key pressure (aftertouch)
        case 0xB0:  // control change
            usage = MIDI_USAGE_PAGE | (midi_msg[1] << 8) | midi_msg[2];
            raw_val = midi_msg[3];
            scaled_val = raw_val * 255 / 127;
            break;
        case 0xC0:  // program change
        case 0xD0:  // channel pressure (aftertouch)
            usage = MIDI_USAGE_PAGE | (midi_msg[1] << 8);
            raw_val = midi_msg[2];
            scaled_val = raw_val * 255 / 127;
            break;
        case 0xE0:  // pitch bend change
            usage = MIDI_USAGE_PAGE | (midi_msg[1] << 8);
            raw_val = (uint16_t) (midi_msg[3] << 7) | midi_msg[2];
            scaled_val = raw_val >> 6;
            break;
        default:
            break;
    }
    if (usage != 0) {
        set_midi_input_state(dev_addr, usage, false, scaled_val);
        set_midi_input_state(dev_addr, usage, true, raw_val);
        if (monitor_enabled) {
            monitor_usage(usage, raw_val, port);
        }
    }
}

void set_input_state(uint32_t usage, int32_t state_raw, int32_t state_scaled) {
    int32_t* state_ptr = get_state_ptr(usage, 0, true);
    if (state_ptr != NULL) {
        *state_ptr = state_raw;
    }
    state_ptr = get_state_ptr(usage, 0, false);
    if (state_ptr != NULL) {
        *state_ptr = state_scaled;
    }
}

struct tlc_range_t {
    uint32_t usage_minimum;
    uint32_t usage_maximum;
    uint8_t tlc;  // top-level collection
};

// Sorts the ranges and joins the ones that overlap or are next to each other.
// Only the first ones that fit in output are kept.
static void rlencode(scratch_list<tlc_range_t>& ranges, usage_rle_list_t& output) {
    std::sort(ranges.begin(), ranges.end(), [](const tlc_range_t& a, const tlc_range_t& b) {
        return std::tie(a.tlc, a.usage_minimum, a.usage_maximum) < std::tie(b.tlc, b.usage_minimum, b.usage_maximum);
    });
    uint32_t start_usage = 0;
    uint32_t count = 0;
    uint8_t tlc = 0;
    for (auto const& range : ranges) {
        if ((start_usage != 0) && (range.tlc == tlc) && (range.usage_minimum <= start_usage + count)) {
            if (range.usage_maximum >= start_usage + count) {
                count = 1 + range.usage_maximum - start_usage;
            }
            continue;
        }
        if (start_usage != 0) {
            output.push_back({ .usage = start_usage, .count = count, .tlc = tlc });
        }
        start_usage = range.usage_minimum;
        count = 1 + range.usage_maximum - range.usage_minimum;
        tlc = range.tlc;
    }
    if (start_usage != 0) {
        output.push_back({ .usage = start_usage, .count = count, .tlc = tlc });
    }
}

bool should_scale_input(const usage_def_t& their_usage) {
    if ((their_usage.size == 1) ||
        (their_usage.is_relative) ||
        ((their_usage.logical_minimum == 0) && (their_usage.logical_maximum == 255)) ||
        ((their_usage.logical_minimum == 1) && (their_usage.logical_maximum == 255)) ||
        ((their_usage.logical_minimum == 0) && (their_usage.logical_maximum == 1)) ||
        (their_usage.logical_minimum == their_usage.logical_maximum)) {
        return false;
    }
    return true;
}

static bool passthrough_compatible(uint32_t usage, uint8_t their_tlc) {
    return tlc_groups_compatible(our_tlc(usage), their_tlc);
}

// What a device interface's state for an input is at rest: 128 for the stick axes
// (X, Y, Z, Rz) when they're 0-255, which they are unless they're raw values we'd scale.
static int32_t input_neutral(uint32_t usage, const usage_def_t& usage_def, bool raw) {
    if (usage_def.is_relative || (usage_def.size == 1) || usage_def.is_array ||
        (raw && usage_def.should_be_scaled)) {
        return 0;
    }
    return default_neutral(usage);
}


// A register has no value at rest of its own. If everything that feeds it agrees on
// one (several devices' sticks, say), it's that, so that they add up around it like
// they would if a single mapping read them all. Otherwise it's 0.
static uint8_t register_default_value(const reverse_mapping_t& rev_map) {
    int32_t agreed = 0;
    bool first = true;
    for (auto const& map_source : rev_map.sources()) {
        int32_t neutral = 0;
        if (!map_source.is_binary && !map_source.is_relative) {
            neutral = map_source.input->neutral;
            if (map_source.value_x1000) {
                neutral /= 1000;
            }
        }
        if (first) {
            agreed = neutral;
            first = false;
        } else if (neutral != agreed) {
            return 0;
        }
    }
    return ((agreed >= 0) && (agreed <= 255)) ? agreed : 0;
}

static void update_their_usages_rle() {
    scratch_list<tlc_range_t> ranges;
    for (auto itf = device_interfaces_begin(); itf != device_interfaces_end(); itf++) {
        for (auto const& input : device_inputs(itf->interface)) {
            ranges.push_back({ input.usage, input.usage + (input.range ? input.range - 1 : 0), input.tlc });
        }
    }
    their_usages_rle.clear();
    rlencode(ranges, their_usages_rle);
}

// An interface_state_key() and the number of the state slot it has, in one number, so
// that sorting them sorts them by key.
#define KEY_SLOT_BITS 11
#define NO_SLOT ((1 << KEY_SLOT_BITS) - 1)
static_assert(MAX_INPUT_STATES <= NO_SLOT);

static inline uint64_t key_slot(uint64_t key, uint16_t slot) {
    return (key << KEY_SLOT_BITS) | slot;
}

static inline uint64_t key_slot_key(uint64_t key_slot) {
    return key_slot >> KEY_SLOT_BITS;
}

static inline uint16_t key_slot_slot(uint64_t key_slot) {
    return key_slot & NO_SLOT;
}

// Stands for a state that we're going to find at the end of the rebuild.
static int32_t pending_state[1];

// Gives each device interface a state for every input of theirs that something reads
// and adds it to the lists of everything that reads it. Called when devices are
// plugged in or unplugged and when the config changes.
void update_their_descriptor_derivates() {
    scratch_reset_high_water();
    update_their_usages_rle();

    // That a list reads an input of a device interface.
    struct pending_ref_t {
        uint64_t key_slot;
        input_list_t* list;
        int16_t neutral;  // the device's, see input_neutral(); for array ranges, the input's number
        uint8_t relative : 1;
        uint8_t binary : 1;
        uint8_t range : 1;  // a usage of an array range

        int16_t neutral_value() const { return range ? 0 : neutral; }
    };
    static_assert(DEVICE_INPUTS_MAX <= INT16_MAX);

    // Inputs that are still used keep their states (and values), the rest are freed.
    auto for_old_states = [](auto&& fn) {
        for (auto const& inputs : report_inputs) {
            for (uint16_t u = inputs.first_used; u < inputs.first_used + inputs.nused; u++) {
                auto const& used = used_inputs[u];
                if (used.state != NULL) {
                    fn(interface_state_key(inputs.interface, used.usage, false), used.state);
                }
                if (used.raw_state != NULL) {
                    fn(interface_state_key(inputs.interface, used.usage, true), used.raw_state);
                }
            }
            for (uint16_t r = inputs.first_range; r < inputs.first_range + inputs.nranges; r++) {
                fn(interface_state_key(inputs.interface, range_states[r].usage, false), range_states[r].state);
            }
        }
        for (auto const& [key, state] : midi_states) {
            fn(key, state);
        }
    };
    scratch_list<uint64_t> old_states;  // key_slot()
    old_states.reserve(used_state_slots - nfree_state_slots);
    for_old_states([&old_states](uint64_t key, const int32_t* state) {
        old_states.push_back(key_slot(key, state - input_state));
    });
    if (old_states.failed()) {
        // No room to keep them: they're all freed, and the inputs start again from their neutral values.
        static uint32_t freed_bits[(MAX_INPUT_STATES + 31) / 32];
        memset(freed_bits, 0, sizeof(freed_bits));
        for_old_states([](uint64_t key, const int32_t* state) {
            uint16_t slot = state - input_state;
            if (!(freed_bits[slot / 32] & (1u << (slot % 32)))) {
                freed_bits[slot / 32] |= 1u << (slot % 32);
                free_state_slot(input_state + slot);
            }
        });
        old_states.release();
    }
    std::sort(old_states.begin(), old_states.end());
    old_states.set_end(std::unique(old_states.begin(), old_states.end()));

    // That was the last we needed of the old tables. old_states is the only scratch block
    // now, it moves up to where they were.
    old_states.drop_kept();
    forget_kept_tables();

    // We get them all first and give them states later. Until then what's going to have
    // a state points at pending_state.
    scratch_list<pending_ref_t> refs;
    // If we run out of room, no device inputs are read at all, rather than some of them.
    bool device_inputs_fit = true;

    // What we make and keep, see kept_array_t.
    scratch_array<report_inputs_t> new_report_inputs;
    scratch_array<used_input_t> new_used_inputs;
    scratch_array<range_state_t> new_range_states;
    scratch_array<usage_def_t> new_rollover_usages;
    scratch_array<int32_t*> new_relative_usages;
    scratch_array<out_usage_def_t> new_device_out_usages;
    scratch_array<midi_state_t> new_midi_states;

    // Which inputs (numbered in the order we go through them) get a scaled state and which
    // a raw one, and for array ranges whether any of their usages are used.
    static uint32_t want_state_bits[(DEVICE_INPUTS_MAX + 31) / 32];
    static uint32_t want_raw_bits[(DEVICE_INPUTS_MAX + 31) / 32];
    memset(want_state_bits, 0, sizeof(want_state_bits));
    memset(want_raw_bits, 0, sizeof(want_raw_bits));
    auto set_bit = [](uint32_t* bits, uint16_t k) { bits[k / 32] |= 1u << (k % 32); };
    auto get_bit = [](const uint32_t* bits, uint16_t k) { return (bits[k / 32] >> (k % 32)) & 1; };
    uint16_t ninputs = 0;

    // The port paths that lists take device inputs from. A device's inputs go to the lists
    // whose port path matches the device's (see port_path_matches()).
    size_t nlists = 0;
    size_t nown = 0;  // our own inputs' lists that keep their single state, see below
    for (auto const& [key, list] : input_lists) {
        nlists++;
        if (is_own_input(key) && (list.count == 1)) {
            nown++;
        }
    }
    scratch_array<uint16_t> list_ports;
    scratch_array<uint16_t> ports;  // the ones that match the current device
    scratch_array<input_list_t*> scaled_lists;
    scratch_array<input_list_t*> raw_lists;
    device_inputs_fit = list_ports.reserve(nlists);
    for (auto const& [key, list] : input_lists) {
        if (!is_own_input(key) && !key_passthrough(key)) {
            list_ports.push_back(key_port(key));
        }
    }
    std::sort(list_ports.begin(), list_ports.end());
    list_ports.set_end(std::unique(list_ports.begin(), list_ports.end()));
    // find_lists() gives at most two scaled and two raw lists for each port (any collection
    // and the input's), and a passthrough one; for array ranges they go in one.
    size_t nports = list_ports.size();
    device_inputs_fit = device_inputs_fit && ports.reserve(nports) &&
                        scaled_lists.reserve(4 * nports + 1) && raw_lists.reserve(2 * nports);
    // Room for our own inputs' refs, whatever happens to the devices'.
    if (!refs.reserve(nown)) {
        log_message(LogType::GENERAL, "Out of room for our own inputs.");
    }
    auto find_ports = [&](uint16_t device_port) {
        ports.clear();
        for (uint16_t port : list_ports) {
            if (port_path_matches(port, device_port)) {
                ports.push_back(port);
            }
        }
    };
    // The top-level collections that lists want inputs from (besides "any").
    uint64_t list_tlcs = 0;
    for (auto const& [key, list] : input_lists) {
        list_tlcs |= (uint64_t) 1 << key_tlc(key);
    }
    auto find_lists = [&](uint32_t usage, uint8_t tlc, bool passthrough) {
        scaled_lists.clear();
        raw_lists.clear();
        bool tlc_lists = (tlc != 0) && (list_tlcs & ((uint64_t) 1 << tlc));
        for (uint16_t port : ports) {
            for (uint8_t list_tlc : { (uint8_t) 0, tlc }) {
                if ((list_tlc != 0) && !tlc_lists) {
                    continue;
                }
                // "Any collection" for our own usages means ours, not a device's that has the same usage.
                if ((list_tlc == 0) && is_remapper_usage(usage)) {
                    continue;
                }
                input_list_t* list = find_input_list(usage, port, false, false, list_tlc);
                if (list != NULL) {
                    scaled_lists.push_back(list);
                }
                list = find_input_list(usage, port, true, false, list_tlc);
                if (list != NULL) {
                    raw_lists.push_back(list);
                }
            }
        }
        if (passthrough) {
            input_list_t* list = find_input_list(usage, 0, false, true);
            if (list != NULL) {
                scaled_lists.push_back(list);
            }
        }
    };

    for (auto itf = device_interfaces_begin(); itf != device_interfaces_end(); itf++) {
        uint16_t interface = itf->interface;
        const interface_info_t* info = find_interface(interface);
        find_ports((info != NULL) ? info->port : 0);
        for (auto const& input : device_inputs(interface)) {
            uint16_t k = ninputs++;
            uint32_t usage = input.usage;
            usage_def_t usage_def = unpack_input(input);
            usage_def.should_be_scaled = should_scale_input(usage_def);
            bool binary = (usage_def.size == 1) || usage_def.is_array;
            if (usage_def.usage_maximum == 0) {
                find_lists(usage, usage_def.tlc, passthrough_compatible(usage, usage_def.tlc));
                bool any_scaled = !scaled_lists.empty();
                bool any_raw = !raw_lists.empty();
                // Only absolute values that we scale have a raw value that's different.
                // Arrays are binary (read_input() writes 0 or 1 to the state), whatever
                // their logical range.
                bool separate_raw = usage_def.should_be_scaled && !binary;
                int32_t scaled_neutral = input_neutral(usage, usage_def, false);
                int32_t raw_neutral = input_neutral(usage, usage_def, true);
                usage_def.state = (any_scaled || (any_raw && !separate_raw)) ? pending_state : NULL;
                usage_def.raw_state = (any_raw && separate_raw) ? pending_state : NULL;

                auto add_refs = [&](scratch_array<input_list_t*>& lists, bool raw, int16_t neutral) {
                    uint64_t key = key_slot(interface_state_key(interface, usage, raw), NO_SLOT);
                    for (input_list_t* list : lists) {
                        refs.push_back({ key, list, neutral, usage_def.is_relative, binary });
                    }
                };
                add_refs(scaled_lists, false, scaled_neutral);
                add_refs(raw_lists, separate_raw, raw_neutral);

                if (usage_def.state != NULL) {
                    set_bit(want_state_bits, k);
                }
                if (usage_def.raw_state != NULL) {
                    set_bit(want_raw_bits, k);
                }
            } else {  // usage_maximum != 0, array range usage
                bool any_used = false;
                for (uint32_t actual_usage = usage; actual_usage <= usage_def.usage_maximum; actual_usage++) {
                    find_lists(actual_usage, usage_def.tlc, passthrough_compatible(actual_usage, usage_def.tlc));
                    for (input_list_t* list : raw_lists) {
                        scaled_lists.push_back(list);
                    }
                    if (!scaled_lists.empty()) {
                        any_used = true;
                    }
                    for (input_list_t* list : scaled_lists) {
                        refs.push_back({ key_slot(interface_state_key(interface, actual_usage, false), NO_SLOT), list, (int16_t) k, false, true, true });
                    }
                }
                if (any_used) {
                    set_bit(want_state_bits, k);
                }
            }
        }
    }

    // MIDI devices: a state for every MIDI input that something reads from the device's port or any port.
    for (auto& [key, list] : input_lists) {
        uint32_t usage = key_usage(key);
        if (!is_ours(usage, key_tlc(key), MIDI_USAGE_PAGE) || key_passthrough(key) || (key_derived(key) != INPUT)) {
            continue;
        }
        bool raw = key_raw(key);
        for (auto const& midi_device : midi_devices) {
            if (!port_path_matches(key_port(key), midi_device.port)) {
                continue;
            }
            refs.push_back({ key_slot(interface_state_key(midi_interface(midi_device.dev_addr), usage, raw), NO_SLOT), &list, 0, false, false });
        }
    }

    // Our own inputs' refs are added further down, and refs can only grow in place until
    // the next scratch block.
    refs.reserve(refs.size() + nown);
    list_ports.release();
    ports.release();
    scaled_lists.release();
    raw_lists.release();
    // No device inputs at all, only our own.
    auto give_up_device_inputs = [&]() {
        if (device_inputs_fit) {
            log_message(LogType::GENERAL, "Out of room for the devices' inputs, none are read.");
        }
        device_inputs_fit = false;
        refs.clear();
        memset(want_state_bits, 0, sizeof(want_state_bits));
        memset(want_raw_bits, 0, sizeof(want_raw_bits));
    };
    if (!device_inputs_fit || refs.failed()) {
        give_up_device_inputs();
    }
    std::sort(refs.begin(), refs.end(), [](const pending_ref_t& a, const pending_ref_t& b) {
        return a.key_slot < b.key_slot;
    });

    // Once they have states, we can fill in what was pending.
    auto find_state = [&refs](uint16_t interface, uint32_t usage, bool raw) -> int32_t* {
        uint64_t key = interface_state_key(interface, usage, raw);
        auto search = std::lower_bound(refs.begin(), refs.end(), key, [](const pending_ref_t& ref, uint64_t key) {
            return key_slot_key(ref.key_slot) < key;
        });
        if ((search == refs.end()) || (key_slot_key(search->key_slot) != key)) {
            return NULL;
        }
        return input_state + key_slot_slot(search->key_slot);
    };
    // The lists of what to read from each report: once to count, before the inputs have
    // states, and once to fill them in, after.
    auto make_report_inputs = [&](bool fill, size_t& nreports, size_t& nused, size_t& nranges, size_t& nrollovers, size_t& nrelative) {
        nreports = nused = nranges = nrollovers = nrelative = 0;
        report_inputs_t* current = NULL;
        bool have_current = false;
        uint16_t current_interface = 0;
        uint8_t current_report_id = 0;
        uint16_t k = 0;
        for (auto itf = device_interfaces_begin(); itf != device_interfaces_end(); itf++) {
            uint16_t interface = itf->interface;
            device_inputs_t inputs = device_inputs(interface);
            for (auto const& input : inputs) {
                uint16_t offset = &input - inputs.first;
                uint8_t report_id = input.report_id;
                // The report's entry, made when it first has something. NULL when counting.
                auto report = [&]() -> report_inputs_t* {
                    if (!have_current || (current_interface != interface) || (current_report_id != report_id)) {
                        have_current = true;
                        current_interface = interface;
                        current_report_id = report_id;
                        nreports++;
                        if (fill) {
                            new_report_inputs.push_back((report_inputs_t){
                                .interface = interface,
                                .report_id = report_id,
                                .first_used = (uint16_t) new_used_inputs.size(),
                                .first_range = (uint16_t) new_range_states.size(),
                                .first_rollover = (uint16_t) new_rollover_usages.size(),
                            });
                            current = &new_report_inputs.back();
                        }
                    }
                    return current;
                };
                bool want_state = get_bit(want_state_bits, k);
                bool want_raw = get_bit(want_raw_bits, k);
                usage_def_t usage_def = unpack_input(input);
                if (input.range == 0) {
                    if (want_state || want_raw) {
                        nused++;
                        if (usage_def.is_relative && want_state) {
                            nrelative++;  // at most
                        }
                        if (fill) {
                            used_input_t used = {
                                .usage = input.usage,
                                .offset = offset,
                                .flags = (uint8_t) ((should_scale_input(usage_def) ? USED_INPUT_SCALED : 0) |
                                                    (usage_def.is_array ? USED_INPUT_ARRAY : 0)),
                                .state = want_state ? find_state(interface, input.usage, false) : NULL,
                                .raw_state = want_raw ? find_state(interface, input.usage, true) : NULL,
                            };
                            if (usage_def.is_relative && (used.state != NULL)) {
                                new_relative_usages.push_back(used.state);
                            }
                            report()->nused++;
                            new_used_inputs.push_back(used);
                        } else {
                            report();
                        }
                    }
                    if (input.usage == ROLLOVER_USAGE) {
                        nrollovers++;
                        if (fill) {
                            report()->nrollovers++;
                            new_rollover_usages.push_back(usage_def);
                        } else {
                            report();
                        }
                    }
                } else {  // array range
                    // The usages that this input gave refs for (refs is sorted by key).
                    uint64_t first_key = interface_state_key(interface, input.usage, false);
                    auto ref = std::lower_bound(refs.begin(), refs.end(), first_key, [](const pending_ref_t& ref, uint64_t key) {
                        return key_slot_key(ref.key_slot) < key;
                    });
                    uint32_t last_usage = 0;
                    bool any = false;
                    for (; (ref != refs.end()) && (key_slot_key(ref->key_slot) < first_key + input.range); ref++) {
                        uint32_t usage = key_slot_key(ref->key_slot) & 0xFFFFFFFF;
                        if (!ref->range || (ref->neutral != k) || (any && (usage == last_usage))) {
                            continue;
                        }
                        any = true;
                        last_usage = usage;
                        nranges++;
                        if (fill) {
                            report()->nranges++;
                            new_range_states.push_back({ .usage = usage, .state = input_state + key_slot_slot(ref->key_slot) });
                        } else {
                            report();
                        }
                    }
                    if (want_state) {
                        nused++;
                        if (fill) {
                            report()->nused++;
                            new_used_inputs.push_back((used_input_t){
                                .usage = input.usage,
                                .offset = offset,
                                .flags = USED_INPUT_ARRAY,
                            });
                        } else {
                            report();
                        }
                    }
                    if ((ROLLOVER_USAGE >= input.usage) && (ROLLOVER_USAGE - input.usage < input.range)) {
                        nrollovers++;
                        if (fill) {
                            report()->nrollovers++;
                            new_rollover_usages.push_back((usage_def_t){
                                .size = usage_def.size,
                                .bitpos = usage_def.bitpos,
                                .is_array = true,
                                .index = usage_def.logical_minimum + ROLLOVER_USAGE - input.usage,
                                .count = usage_def.count,
                            });
                        } else {
                            report();
                        }
                    }
                }
                k++;
            }
        }
    };

    auto is_midi_key = [](uint64_t key) {
        uint16_t interface = key >> 33;  // see interface_state_key()
        return (interface != OUR_OUT_INTERFACE) && (interface == midi_interface(interface >> 8));
    };
    // Room for what we make, before anything gets a state, so that if there isn't
    // enough, no state has to be taken back.
    size_t nreports, nused, nranges, nrollovers, nrelative;
    bool tables_fit = false;
    for (int attempt = 0; attempt < 2; attempt++) {
        make_report_inputs(false, nreports, nused, nranges, nrollovers, nrelative);
        size_t nmidi_states = 0;  // at most
        for (auto const& ref : refs) {
            nmidi_states += is_midi_key(key_slot_key(ref.key_slot));
        }
        tables_fit = new_report_inputs.reserve(nreports) &&
                     new_used_inputs.reserve(nused) &&
                     new_range_states.reserve(nranges) &&
                     new_rollover_usages.reserve(nrollovers) &&
                     new_relative_usages.reserve(nrelative) &&
                     new_midi_states.reserve(nmidi_states);
        if (tables_fit) {
            break;
        }
        new_midi_states.release();
        new_relative_usages.release();
        new_rollover_usages.release();
        new_range_states.release();
        new_used_inputs.release();
        new_report_inputs.release();
        // Without the device inputs, there's only what reads rollover.
        give_up_device_inputs();
    }

    // Both are sorted by key. First the inputs that had a state before get the same one
    // and the states that nothing needs any more are freed, then the new inputs get theirs.
    auto ref = refs.begin();
    for (uint64_t old_state : old_states) {
        while ((ref != refs.end()) && (key_slot_key(ref->key_slot) < key_slot_key(old_state))) {
            ref++;
        }
        bool used = false;
        for (; (ref != refs.end()) && (key_slot_key(ref->key_slot) == key_slot_key(old_state)); ref++) {
            ref->key_slot = old_state;
            used = true;
        }
        if (!used) {
            free_state_slot(input_state + key_slot_slot(old_state));
        }
    }
    old_states.release();
    for (ref = refs.begin(); ref != refs.end(); ref++) {
        if (key_slot_slot(ref->key_slot) != NO_SLOT) {
            continue;
        }
        uint64_t key = key_slot_key(ref->key_slot);
        if ((ref != refs.begin()) && (key_slot_key((ref - 1)->key_slot) == key)) {
            ref->key_slot = (ref - 1)->key_slot;
            continue;
        }
        int32_t* state = alloc_state_slot();
        if (state != NULL) {
            *state = ref->neutral_value();
            *(state + PREV_STATE_OFFSET) = ref->neutral_value();
            ref->key_slot = key_slot(key, state - input_state);
        }
    }
    // the ones we didn't have a state for
    refs.set_end(std::remove_if(refs.begin(), refs.end(), [](const pending_ref_t& ref) {
        return key_slot_slot(ref.key_slot) == NO_SLOT;
    }));

    if (tables_fit) {
        make_report_inputs(true, nreports, nused, nranges, nrollovers, nrelative);
    }
    for (auto& inputs : new_report_inputs) {
        // read_input_range() looks states up with a binary search, but a report can have
        // more than one array range (keys and consumer keys, say), in any order
        std::sort(new_range_states.begin() + inputs.first_range, new_range_states.begin() + inputs.first_range + inputs.nranges, [](const range_state_t& a, const range_state_t& b) {
            return a.usage < b.usage;
        });
        // Some keyboards have the same usage as both non-array and array inputs.
        // By reading the non-array ones first we get the right result regardless of which they actually use.
        std::sort(new_used_inputs.begin() + inputs.first_used, new_used_inputs.begin() + inputs.first_used + inputs.nused, [](const used_input_t& a, const used_input_t& b) {
            return (a.flags & USED_INPUT_ARRAY) < (b.flags & USED_INPUT_ARRAY);
        });
    }
    std::sort(new_report_inputs.begin(), new_report_inputs.end(), [](const report_inputs_t& a, const report_inputs_t& b) {
        return std::tie(a.interface, a.report_id) < std::tie(b.interface, b.report_id);
    });

    for (auto const& ref : refs) {
        uint64_t key = key_slot_key(ref.key_slot);
        if (is_midi_key(key)) {
            new_midi_states.push_back({ .key = key, .state = input_state + key_slot_slot(ref.key_slot) });
        }
    }
    std::sort(new_midi_states.begin(), new_midi_states.end(), [](const midi_state_t& a, const midi_state_t& b) { return a.key < b.key; });
    new_midi_states.set_end(std::unique(new_midi_states.begin(), new_midi_states.end(), [](const midi_state_t& a, const midi_state_t& b) { return a.key == b.key; }));

    for (auto& [key, list] : input_lists) {
        if (is_own_input(key) && (list.count == 1)) {
            refs.push_back({ key_slot(0, input_refs[list.offset]), &list, 0, false, false });
        }
    }

    std::sort(refs.begin(), refs.end(), [](const pending_ref_t& a, const pending_ref_t& b) {
        return (a.list != b.list) ? (a.list < b.list) : (key_slot_slot(a.key_slot) < key_slot_slot(b.key_slot));
    });
    // A list reads a state once, even if the input is in several reports, and it's
    // relative or binary if it is in any of them.
    if (!refs.empty()) {
        auto kept = refs.begin();
        for (auto ref = refs.begin() + 1; ref != refs.end(); ref++) {
            if ((ref->list == kept->list) && (key_slot_slot(ref->key_slot) == key_slot_slot(kept->key_slot))) {
                kept->relative |= ref->relative;
                kept->binary |= ref->binary;
            } else {
                *++kept = *ref;
            }
        }
        refs.set_end(kept + 1);
    }

    for (auto& [key, list] : input_lists) {
        list.offset = 0;
        list.count = 0;
        list.neutral = is_own_input(key) ? 0 : default_neutral(key & 0xFFFFFFFF);
        list.merge = is_own_input(key) ? Merge::SUM : default_merge(key & 0xFFFFFFFF);
    }
    ninput_refs = 0;
    for (auto const& pending : refs) {
        if (ninput_refs >= INPUT_REFS_MAX) {
            printf("Too many inputs read, %lu ignored\n", (unsigned long) (refs.end() - &pending));
            break;
        }
        if (pending.list->count == 0) {
            pending.list->offset = ninput_refs;
            // Devices whose inputs we add up should agree on this; if they don't, the first one wins.
            pending.list->neutral = pending.neutral_value();
            // Lists that only buttons feed are 0/1.
            if (pending.list->merge == Merge::SUM) {
                pending.list->merge = pending.binary ? Merge::ANY : Merge::SUM;
            }
        } else if (!pending.binary && (pending.list->merge == Merge::ANY)) {
            pending.list->merge = Merge::SUM;
        }
        input_refs[ninput_refs++] = key_slot_slot(pending.key_slot);
        pending.list->count++;
    }

    std::sort(new_relative_usages.begin(), new_relative_usages.end());
    new_relative_usages.set_end(std::unique(new_relative_usages.begin(), new_relative_usages.end()));

    // What kind of inputs feed a list (refs is sorted by list).
    auto list_kind = [&refs](const input_list_t* list, bool& relative, bool& binary) {
        relative = false;
        binary = false;
        auto it = std::lower_bound(refs.begin(), refs.end(), list,
            [](const pending_ref_t& a, const input_list_t* list) { return a.list < list; });
        for (; (it != refs.end()) && (it->list == list); it++) {
            relative |= it->relative;
            binary |= it->binary;
        }
    };

    auto set_source_kinds = [&list_kind](reverse_mapping_t& rev_map) {
        for (auto& map_source : rev_map.sources()) {
            if (map_source.sticky || map_source.tap || map_source.hold) {
                // the states these read are on/off
                map_source.is_relative = false;
                map_source.is_binary = true;
                continue;
            }
            bool relative;
            bool binary;
            list_kind(map_source.input, relative, binary);
            map_source.is_relative = relative;
            map_source.is_binary = (binary &&
                                       (map_source.usage != H_SCROLL_USAGE) &&
                                       !((map_source.usage >= 0x00010030) && (map_source.usage <= 0x00010039))) ||
                                   ((map_source.usage & 0xFFFF0000) == GPIO_USAGE_PAGE);
        }
    };

    for (auto& rev_map : reverse_mapping_macros) {
        set_source_kinds(rev_map);
    }

    // The devices' outputs that a target goes to. Returns whether any device has it as an
    // output (then it doesn't go to our own report even if no device's port matches).
    //
    // Our own usages stay ours, even if a device has an output with the same usage (force
    // feedback joysticks have X and Y in their output reports). To send to such an output,
    // the target has to say which port the device is on.
    auto for_device_outputs = [](const reverse_mapping_t& rev_map, auto&& fn) -> bool {
        if (rev_map.has_own_usage && (rev_map.target_tlc != 0) && (rev_map.target_port == 0)) {
            return false;
        }
        bool found = false;
        for (auto const& info : interfaces) {
            if (!info.used) {
                continue;
            }
            device_outputs_t outputs = device_outputs(info);
            auto output = std::lower_bound(outputs.begin(), outputs.end(), rev_map.target, [](const device_output_t& a, uint32_t usage) { return a.usage < usage; });
            for (; (output != outputs.end()) && (output->usage == rev_map.target); output++) {
                found = true;
                const out_report_t* report = find_out_report(info.interface, output->report_id);
                // A target without a top-level collection goes to any device's output.
                if ((report != NULL) &&
                    port_path_matches(rev_map.target_port, info.port) &&
                    ((rev_map.target_tlc == 0) || (rev_map.target_tlc == output->tlc))) {
                    fn((out_usage_def_t){
                        .data = out_report_data(*report),
                        .len = report->size,
                        .size = output->size,
                        .bitpos = output->bitpos,
                    });
                }
            }
        }
        return found;
    };
    auto passthrough_rev_map = [](const passthrough_t& passthrough) {
        return (reverse_mapping_t){
            .target = passthrough.target,
            .has_own_usage = (passthrough.flags & PASSTHROUGH_OWN_MASK) != PASSTHROUGH_OWN_NONE,
            .target_tlc = passthrough.target_tlc,
        };
    };
    size_t ndevice_out_usages = 0;
    for (auto const& rev_map : reverse_mapping) {
        for_device_outputs(rev_map, [&ndevice_out_usages](const out_usage_def_t&) { ndevice_out_usages++; });
    }
    for (auto const& passthrough : passthroughs) {
        if (passthrough.flags & PASSTHROUGH_LEADS) {
            for_device_outputs(passthrough_rev_map(passthrough), [&ndevice_out_usages](const out_usage_def_t&) { ndevice_out_usages++; });
        }
    }
    if (!new_device_out_usages.reserve(ndevice_out_usages)) {
        log_message(LogType::GENERAL, "Out of room for the devices' outputs, none are written.");
    }

    for (auto& rev_map : reverse_mapping) {
        set_source_kinds(rev_map);
        if (is_ours(rev_map.target, rev_map.target_tlc, REGISTER_USAGE_PAGE)) {
            rev_map.default_value = register_default_value(rev_map);
        }
        rev_map.first_device_usage = new_device_out_usages.data() + new_device_out_usages.size();
        rev_map.to_devices = for_device_outputs(rev_map, [&new_device_out_usages](const out_usage_def_t& out_usage) { new_device_out_usages.push_back(out_usage); });
        rev_map.ndevice_usages = new_device_out_usages.data() + new_device_out_usages.size() - rev_map.first_device_usage;
    }
    for (auto& passthrough : passthroughs) {
        // like set_source_kinds() for the one source
        map_source_t source = {
            .usage = (passthrough.flags & PASSTHROUGH_FROM_HOST) ? passthrough.target : passthrough_source(passthrough.target),
            .input = input_lists.list_at(passthrough.list),
        };
        reverse_mapping_t rev_map = { .nsources = 1, .first_source = &source };
        set_source_kinds(rev_map);
        passthrough.flags &= ~(PASSTHROUGH_SOURCE_RELATIVE | PASSTHROUGH_SOURCE_BINARY | PASSTHROUGH_TO_DEVICES);
        passthrough.flags |= (source.is_relative ? PASSTHROUGH_SOURCE_RELATIVE : 0) | (source.is_binary ? PASSTHROUGH_SOURCE_BINARY : 0);
        passthrough.first_device_usage = new_device_out_usages.size();
        passthrough.ndevice_usages = 0;
        if (!(passthrough.flags & PASSTHROUGH_LEADS)) {
            continue;  // the target's reverse mapping or its first passthrough_t has them
        }
        // At most 255 devices' outputs, ndevice_usages is a byte.
        if (for_device_outputs(passthrough_rev_map(passthrough), [&new_device_out_usages, &passthrough](const out_usage_def_t& out_usage) {
                if (new_device_out_usages.size() - passthrough.first_device_usage < UINT8_MAX) {
                    new_device_out_usages.push_back(out_usage);
                }
            })) {
            passthrough.flags |= PASSTHROUGH_TO_DEVICES;
        }
        passthrough.ndevice_usages = new_device_out_usages.size() - passthrough.first_device_usage;
    }

    // Now what we keep is all that's left in the scratch area. It goes to the top of it.
    old_states.release();
    refs.release();
    scratch_piece_t pieces[] = {
        new_report_inputs.piece(),
        new_used_inputs.piece(),
        new_range_states.piece(),
        new_rollover_usages.piece(),
        new_relative_usages.piece(),
        new_device_out_usages.piece(),
        new_midi_states.piece(),
    };
    uint8_t* old_device_out_usages = (uint8_t*) new_device_out_usages.data();
    bool kept_them = scratch_keep(pieces, sizeof(pieces) / sizeof(pieces[0]));
    if (!kept_them) {
        // Can't happen, they're all in the scratch area already. But if it did, the devices'
        // inputs and outputs are left out (and the states they have stay taken until
        // the config changes).
        printf("Couldn't keep the devices' tables.\n");
        for (auto& rev_map : reverse_mapping) {
            rev_map.ndevice_usages = 0;
        }
        for (auto& passthrough : passthroughs) {
            passthrough.ndevice_usages = 0;
        }
        for (auto& piece : pieces) {
            piece = {};
        }
        new_report_inputs.clear();
        new_used_inputs.clear();
        new_range_states.clear();
        new_rollover_usages.clear();
        new_relative_usages.clear();
        new_device_out_usages.clear();
        new_midi_states.clear();
    }
    auto keep = [kept_them](auto& kept, auto& made, const scratch_piece_t& piece) {
        kept = { (std::remove_reference_t<decltype(*kept.data_)>*) piece.data, made.size() };
        if (kept.size_ == 0) {
            kept.data_ = NULL;
        }
        if (kept_them) {
            made.forget();
        } else {
            made.release();
        }
    };
    keep(report_inputs, new_report_inputs, pieces[0]);
    keep(used_inputs, new_used_inputs, pieces[1]);
    keep(range_states, new_range_states, pieces[2]);
    keep(rollover_usages, new_rollover_usages, pieces[3]);
    keep(relative_usages, new_relative_usages, pieces[4]);
    keep(device_out_usages, new_device_out_usages, pieces[5]);
    keep(midi_states, new_midi_states, pieces[6]);
    device_outputs_moved = false;
    size_t kept_bytes = 0;
    for (auto const& piece : pieces) {
        kept_bytes += piece.size;
    }
    printf("Devices' tables: %u bytes; this rebuild used up to %u of the scratch area's %u bytes.\n", (unsigned) kept_bytes, (unsigned) scratch_high_water(), (unsigned) scratch_size());
#ifdef MEMORY_CHECKS
    log_message(LogType::GENERAL, "Devices' tables: %u bytes, scratch used up to %u of %u", (unsigned) kept_bytes, (unsigned) scratch_high_water(), (unsigned) scratch_size());
#endif
    for (auto& rev_map : reverse_mapping) {
        if (rev_map.ndevice_usages > 0) {
            rev_map.first_device_usage = device_out_usages.data() + (rev_map.first_device_usage - (out_usage_def_t*) old_device_out_usages);
        }
    }

}

void parse_our_descriptor() {
    // What's left of relative movement belonged to the old inputs.
    std::fill(accumulated, accumulated + OUR_INPUTS_MAX, 0);
    nour_inputs = 0;
    nour_input_order = 0;
    our_usages_rle.clear();
    our_out_has_report_id = false;
    our_tlcs = 0;
    our_array_range_usages.clear();
    have_dpad = false;

    our_reports.clear();

    // In the boot protocol, the reports are the boot keyboard's or the boot mouse's.
    const uint8_t* descriptor = our_descriptor->descriptor;
    uint32_t descriptor_length = our_descriptor->descriptor_length;
    if (boot_protocol_active && (our_boot_protocol == BOOT_PROTOCOL_KEYBOARD)) {
        descriptor = boot_kb_report_descriptor;
        descriptor_length = boot_kb_report_descriptor_length;
    } else if (boot_protocol_active && (our_boot_protocol == BOOT_PROTOCOL_MOUSE)) {
        descriptor = boot_mouse_report_descriptor;
        descriptor_length = boot_mouse_report_descriptor_length;
    }
    // our outputs are inputs (from the host)
    my_mutex_enter(MutexId::THEIR_USAGES);
    parsed_inputs_t our_usages = { .items = our_inputs, .n = 0, .room = OUR_INPUTS_MAX, .dropped = 0 };
    parsed_inputs_t our_out_usages = device_inputs_start(OUR_OUT_INTERFACE);
    parse_descriptor(&our_usages, &our_out_usages, NULL, our_out_has_report_id, descriptor, descriptor_length);
    device_inputs_commit(OUR_OUT_INTERFACE, our_out_usages);
    nour_inputs = our_usages.n;
    std::sort(our_inputs, our_inputs + nour_inputs, [](const packed_input_t& a, const packed_input_t& b) {
        return (a.report_id != b.report_id) ? (a.report_id < b.report_id) : (a.usage < b.usage);
    });

    uint16_t report_bytes = 0;
    uint16_t reports_dropped = 0;
    for (uint16_t i = 0; i < nparsed_reports; i++) {
        if (parsed_reports[i].type != ReportType::INPUT) {
            continue;
        }
        uint16_t size = parsed_reports[i].bits / 8;
        if ((our_reports.size() == OUR_REPORTS_MAX) || (size > OUR_REPORT_BYTES_MAX - report_bytes)) {
            reports_dropped++;
            continue;
        }
        our_report_t our_report = {
            .id = parsed_reports[i].report_id,
            .size = size,
            .buffer = our_report_buffers + 4 * report_bytes,
        };
        report_bytes += size;
        memset(our_report.buffer, 0, 4 * size);
        our_reports.push_back(our_report);
    }
    my_mutex_exit(MutexId::THEIR_USAGES);
    if (reports_dropped > 0) {
        log_message(LogType::GENERAL, "Too many reports, %u of our descriptor's ignored", reports_dropped);
    }
    if ((our_usages.dropped > 0) || (our_out_usages.dropped > 0)) {
        log_message(LogType::GENERAL, "Too many inputs, %lu of our descriptor's ignored", (unsigned long) (our_usages.dropped + our_out_usages.dropped));
    }
    // send them in a fixed order (by report ID)
    std::sort(our_reports.begin(), our_reports.end(), [](auto const& a, auto const& b) { return a.id < b.id; });

    scratch_list<tlc_range_t> our_usage_ranges;
    uint16_t ranges_dropped = 0;
    for (uint16_t i = 0; i < nour_inputs; i++) {
        uint32_t usage = our_inputs[i].usage;
        usage_def_t usage_def = unpack_input(our_inputs[i]);
        our_report_t* our_report = find_our_report(our_inputs[i].report_id);
        {
            if (usage_def.usage_maximum == 0) {
                our_tlcs |= (uint64_t) 1 << usage_def.tlc;
                if (usage == DPAD_USAGE) {
                    our_dpad_usage = usage_def;
                    have_dpad = true;
                    our_tlcs |= (uint64_t) 1 << REMAPPER_TLC;
                }
                our_usage_ranges.push_back({ usage, usage, usage_def.tlc });

                if (our_report == nullptr) {
                    continue;
                }
                if (usage_def.is_relative) {
                    put_bits(our_report->relative_mask(), our_report->size, usage_def.bitpos, usage_def.size, 0xFFFFFFFF);
                } else {
                    put_bits(our_report->absolute_mask(), our_report->size, usage_def.bitpos, usage_def.size, 0xFFFFFFFF);
                }
            } else {  // array range
                if (!our_array_range_usages.push_back((usage_usage_def_t){
                        .usage = usage,
                        .usage_def = usage_def,
                    })) {
                    ranges_dropped++;
                    continue;
                }
                our_tlcs |= (uint64_t) 1 << usage_def.tlc;
                our_usage_ranges.push_back({ usage, usage_def.usage_maximum, usage_def.tlc });
                if (our_report != nullptr) {
                    put_bits(our_report->absolute_mask(), our_report->size, usage_def.bitpos, usage_def.size * usage_def.count, 0xFFFFFFFF);
                }
            }
        }
    }

    rlencode(our_usage_ranges, our_usages_rle);
    if (ranges_dropped > 0) {
        log_message(LogType::GENERAL, "Too many array ranges, %u of our descriptor's ignored", ranges_dropped);
    }

    std::fill(our_relative_inputs, our_relative_inputs + (OUR_INPUTS_MAX + 31) / 32, 0);
    for (uint16_t i = 0; i < nour_inputs; i++) {
        if (our_inputs[i].range == 0) {
            our_input_order[nour_input_order++] = i;
        }
        if (our_inputs[i].flags & DEVICE_INPUT_RELATIVE) {
            our_relative_inputs[i / 32] |= 1u << (i % 32);
        }
    }
    std::sort(our_input_order, our_input_order + nour_input_order, [](uint16_t a, uint16_t b) {
        return our_usage_key(our_inputs[a].tlc, our_inputs[a].usage) < our_usage_key(our_inputs[b].tlc, our_inputs[b].usage);
    });
}

void print_stats() {
    printf("%" PRIu32 " %" PRIu32 " %" PRIu32 "\n", reports_received, reports_sent, processing_time);
    reports_received = 0;
    reports_sent = 0;
    processing_time = 0;
}

void reset_state() {
    std::fill(registers.begin(), registers.end(), 0);
    std::fill(expression_valid, expression_valid + MAX_EXPRESSIONS, false);
    std::fill(accumulated, accumulated + OUR_INPUTS_MAX, 0);
    layer_state_mask = 1;
    frame_counter = 0;
}

// Registers the config doesn't use don't exist, so setting them does nothing.
void set_register(uint16_t number, int32_t value) {
    if ((number >= 1) && (number <= registers.size())) {
        registers[number - 1] = value;
    }
}

void set_monitor_enabled(bool enabled) {
    if (monitor_enabled != enabled) {
        for (auto& entry : monitor_states) {
            entry.used = false;
        }
        monitor_enabled = enabled;
    }
}

// The port without the interface, as in the list of connected devices.
static void log_device(const char* what, uint16_t vid, uint16_t pid, uint16_t port) {
    log_message(LogType::GENERAL, "Device %s: %04x:%04x on port %d.%d.%d", what, vid, pid, port >> 12, (port >> 8) & 0x0F, (port >> 4) & 0x0F);
}

static bool add_device(uint8_t dev_addr, uint16_t vid, uint16_t pid, uint16_t port) {
    connected_device_t* device = find_device(dev_addr);
    if (device == NULL) {
        log_device("connected", vid, pid, port);
        if (!devices.push_back({ .dev_addr = dev_addr })) {
            return false;
        }
        device = &devices.back();
    }
    device->port = port & 0xFFF0;
    device->vid = vid;
    device->pid = pid;
    return true;
}

void device_connected_callback(uint16_t interface, uint16_t vid, uint16_t pid, uint16_t port) {
    add_device(interface >> 8, vid, pid, port);
    interface_info_t* info = add_interface(interface);
    if (info != NULL) {
        info->port = port;
    }
    if (our_descriptor->device_connected != nullptr) {
        our_descriptor->device_connected(interface, vid, pid);
    }
}

void device_disconnected_callback(uint8_t dev_addr) {
    connected_device_t* device = find_device(dev_addr);
    if (device != NULL) {
        log_device("disconnected", device->vid, device->pid, device->port);
        *device = devices.back();
        devices.pop_back();
    }
    if (our_descriptor->device_disconnected != nullptr) {
        our_descriptor->device_disconnected(dev_addr);
    }
    clear_descriptor_data(dev_addr);
}

void midi_device_connected(uint8_t dev_addr, uint16_t vid, uint16_t pid, uint16_t port) {
    add_device(dev_addr, vid, pid, port);
    midi_device_disconnected(dev_addr);  // in case we didn't hear about it
    if (!midi_devices.push_back({ .dev_addr = dev_addr, .port = port })) {
        log_message(LogType::GENERAL, "Too many MIDI devices, %04x:%04x ignored", vid, pid);
        return;
    }
    their_descriptor_updated = true;
}

void midi_device_disconnected(uint8_t dev_addr) {
    for (auto it = midi_devices.begin(); it != midi_devices.end(); it++) {
        if (it->dev_addr == dev_addr) {
            std::copy(it + 1, midi_devices.end(), it);
            midi_devices.pop_back();
            their_descriptor_updated = true;
            break;
        }
    }
}

connected_devices_t get_connected_devices() {
    connected_devices_t sorted = devices;
    std::sort(sorted.begin(), sorted.end(), [](auto const& a, auto const& b) {
        return (a.port != b.port) ? (a.port < b.port) : (a.dev_addr < b.dev_addr);
    });
    return sorted;
}

uint16_t handle_get_report0(uint8_t report_id, uint8_t* buffer, uint16_t reqlen) {
    if (our_descriptor->handle_get_report != nullptr) {
        return our_descriptor->handle_get_report(report_id, buffer, reqlen);
    }
    return 0;
}

void handle_set_report0(uint8_t report_id, const uint8_t* buffer, uint16_t reqlen) {
    if (our_descriptor->handle_set_report != nullptr) {
        our_descriptor->handle_set_report(report_id, buffer, reqlen);
    }
}

bool set_report0_synchronous(uint8_t report_id) {
    if (our_descriptor->set_report_synchronous != nullptr) {
        return our_descriptor->set_report_synchronous(report_id);
    }
    return false;
}

void handle_get_report_response(uint16_t interface, uint8_t report_id, uint8_t* report, uint16_t len) {
    if (our_descriptor->handle_get_report_response != nullptr) {
        our_descriptor->handle_get_report_response(interface, report_id, report, len);
    }
}

void handle_set_report_complete(uint16_t interface, uint8_t report_id) {
    if (our_descriptor->handle_set_report_complete != nullptr) {
        our_descriptor->handle_set_report_complete(interface, report_id);
    }
}
