#ifndef _TYPES_H_
#define _TYPES_H_

#include <stdint.h>
#include <cstddef>

enum class ConfigCommand : int8_t {
    NO_COMMAND = 0,
    RESET_INTO_BOOTSEL = 1,
    SET_CONFIG = 2,
    GET_CONFIG = 3,
    CLEAR_MAPPING = 4,
    ADD_MAPPING = 5,
    GET_MAPPING = 6,
    PERSIST_CONFIG = 7,
    GET_OUR_USAGES = 8,
    GET_THEIR_USAGES = 9,
    SUSPEND = 10,
    RESUME = 11,
    PAIR_NEW_DEVICE = 12,
    CLEAR_BONDS = 13,
    CLEAR_MACROS = 15,
    APPEND_TO_MACRO = 16,
    GET_MACRO = 17,
    INVALID_COMMAND = 18,
    CLEAR_EXPRESSIONS = 19,
    APPEND_TO_EXPRESSION = 20,
    GET_EXPRESSION = 21,
    SET_MONITOR_ENABLED = 22,
    CLEAR_QUIRKS = 23,
    ADD_QUIRK = 24,
    GET_QUIRK = 25,
    // protobuf config (framing version 19)
    READ_BEGIN = 30,
    READ_CHUNK = 31,
    WRITE_BEGIN = 32,
    WRITE_CHUNK = 33,
    WRITE_COMMIT = 34,
    PERSIST = 35,
    REBOOT = 36,
    SET_REGISTERS = 37,
};

// Top-level collections (usage page << 16 | usage, e.g. 0x00010002 for Mouse) are
// kept as small numbers: intern_tlc() gives a collection's number (0 if there's no
// room for more, which means "unknown"), tlc_usage() the other way.
#define MAX_TLCS 64
uint8_t intern_tlc(uint32_t tlc_usage);
uint32_t tlc_usage(uint8_t tlc);

// Our own made-up usages (pages 0xFFF1 to 0xFFFA: layers, macros, expressions, GPIO
// pins, registers, digipots, MIDI, ADC inputs, D-pad directions, actions) are in a top-level
// collection of our own, which is always number 1. A source or target that doesn't say
// which collection one of those is in means ours. That includes the D-pad directions we
// make from devices' hat switches, whatever collection the hat switch is in.
#define REMAPPER_TLC_USAGE 0xFFF00001
#define REMAPPER_TLC 1

inline bool is_remapper_usage(uint32_t usage) {
    return (usage >= 0xFFF10000) && (usage < 0xFFFB0000);
}

inline uint8_t canonical_tlc(uint32_t usage, uint8_t tlc) {
    return ((tlc == 0) && is_remapper_usage(usage)) ? REMAPPER_TLC : tlc;
}

struct usage_def_t {
    uint8_t report_id;
    uint8_t size;
    uint16_t bitpos;
    bool is_relative;
    bool is_array = false;
    bool should_be_scaled = false;
    uint8_t tlc = 0;  // top-level collection the input is in, intern_tlc(); 0 = unknown
    int32_t logical_minimum;
    int32_t logical_maximum;
    uint32_t index = 0;      // for arrays
    uint32_t count = 0;      // for arrays
    uint32_t usage_maximum;  // effective, for arrays/usage ranges
    int32_t* state = NULL;      // this interface's state for the input, scaled
    int32_t* raw_state = NULL;  // and its raw value, if that's different
    uint16_t index_mask = 0;
};

struct usage_usage_def_t {
    uint32_t usage;
    usage_def_t usage_def;
};

enum class Op : int8_t {
    PUSH = 0,
    PUSH_HEX = 1,  // a value as is, written in hex (usages in older configs)
    INPUT_STATE_RAW = 2,
    ADD = 3,
    MUL = 4,
    EQ = 5,
    TIME = 6,
    MOD = 7,
    GT = 8,
    NOT = 9,
    INPUT_STATE_BINARY = 10,
    ABS = 11,
    DUP = 12,
    SIN = 13,
    COS = 14,
    DEBUG = 15,
    AUTO_REPEAT = 16,
    RELU = 17,
    CLAMP = 18,
    SCALING = 19,
    LAYER_STATE = 20,
    STICKY_STATE = 21,
    TAP_STATE = 22,
    HOLD_STATE = 23,
    BITWISE_OR = 24,
    BITWISE_AND = 25,
    BITWISE_NOT = 26,
    PREV_INPUT_STATE_RAW = 27,
    PREV_INPUT_STATE_BINARY = 28,
    STORE = 29,
    RECALL = 30,
    SQRT = 31,
    ATAN2 = 32,
    ROUND = 33,
    PORT = 34,
    DPAD = 35,
    EOL = 36,
    INPUT_STATE_FP32 = 37,
    PREV_INPUT_STATE_FP32 = 38,
    MIN = 39,
    MAX = 40,
    IFTE = 41,
    DIV = 42,
    SWAP = 43,
    MONITOR = 44,
    SIGN = 45,
    SUB = 46,
    PRINT_IF = 47,
    TIME_SEC = 48,
    LT = 49,
    PLUGGED_IN = 50,
    INPUT_STATE = 51,
    PREV_INPUT_STATE = 52,
    DEADZONE = 53,
    DEADZONE2 = 54,
    PUSH_USAGE = 55,  // a usage, as is
    COMMENT = 56,     // only in stored configs, dropped when they're loaded
    AND = 57,
    OR = 58,
    MACROQ = 59,
};

// PUSH, PUSH_HEX and PUSH_USAGE are followed by a value. PUSH_HEX and PUSH_USAGE push it
// as is, along with the top-level collection that the input state ops should read it from.
inline bool op_has_operand(Op op) {
    return (op == Op::PUSH) || (op == Op::PUSH_HEX) || (op == Op::PUSH_USAGE);
}

inline bool op_pushes_usage(Op op) {
    return (op == Op::PUSH_HEX) || (op == Op::PUSH_USAGE);
}

// What something reads as an input: the states of all device interfaces that have
// it, or for inputs that don't come from devices (expressions, registers, GPIO, ADC,
// tap/hold/sticky states) a single state of our own. offset/count into input_refs.
// How a list's value comes from several devices' states.
enum class Merge : uint8_t {
    SUM = 0,  // neutral plus the sum of the deviations from it (stick axes, relative inputs, ...)
    MAX = 1,  // the largest one (triggers)
    ANY = 2,  // 1 if any of them is non-zero (buttons)
};

// neutral is the value at rest, what the list reads when it's empty and what the
// devices' deviations are added up from.
struct input_list_t {
    uint16_t offset = 0;
    uint16_t count = 0;
    int16_t neutral = 0;
    Merge merge = Merge::SUM;
};

struct expr_elem_t {
    Op op;
    uint8_t tlc = 0;  // for op_pushes_usage(): the usage's top-level collection, intern_tlc(); 0 = any
    uint32_t val = 0;
    const input_list_t* input = NULL;
};

struct map_source_t {
    uint32_t usage;
    int32_t scaling = 1000;  // * 1000
    bool sticky = false;
    bool tap = false;
    bool hold = false;
    bool is_relative = false;
    bool is_binary = false;
    bool value_x1000 = false;  // expressions and registers hold values * 1000
    uint8_t layer_mask = 1;
    // What the mapping reads: the input itself, its tap or hold state,
    // or for sticky mappings the sticky state (one bit per layer).
    const input_list_t* input;
    int32_t accumulated_scroll;
    uint64_t last_scroll_timestamp;  // XXX we can make this 32 or less bits
};

struct out_usage_def_t {
    uint8_t* data;
    uint16_t len;
    uint8_t size;
    uint16_t bitpos;
    uint8_t array_count;
    uint32_t array_index;
};

// A part of an array that's allocated all at once.
template <typename T>
struct span_t {
    T* first;
    T* last;  // one past
    T* begin() const { return first; }
    T* end() const { return last; }
    size_t size() const { return last - first; }
};

struct reverse_mapping_t {
    uint32_t target;
    uint8_t default_value = 0;  // should be int32_t theoretically, but currently all defaults fit uint8_t
    bool is_relative : 1;
    bool has_own_usage : 1;
    bool to_devices : 1;  // the target is (or was) a device's output, see our_usages()
    bool has_passthroughs : 1;  // it has passthrough sources, see first_passthrough
    uint16_t target_port = 0;  // port_path() of the devices whose outputs it goes to, 0 = all
    uint8_t target_tlc = 0;  // canonical_tlc() of the target
    uint8_t our_input = 0;  // relative targets (always one of our inputs): the index in our_inputs
    // In passthroughs: where this target's passthrough sources start, if it has any (they
    // go on until the next PASSTHROUGH_LEADS or the next reverse mapping's). The lone
    // passthrough targets that come before it in target order are the ones before that.
    uint16_t first_passthrough = 0;
    uint16_t nsources = 0;
    uint16_t ndevice_usages = 0;
    out_usage_def_t own_usage;  // where the value goes if it's not a device's output
    map_source_t* first_source = nullptr;          // in map_sources
    out_usage_def_t* first_device_usage = nullptr;  // in device_out_usages

    span_t<map_source_t> sources() const { return { first_source, first_source + nsources }; }
    span_t<const out_usage_def_t> our_usages() const {
        if (to_devices) {
            return { first_device_usage, first_device_usage + ndevice_usages };
        }
        return { &own_usage, &own_usage + has_own_usage };
    }
};

// A source from unmapped passthrough, in less room than a map_source_t. A target that only
// passthrough feeds has no reverse_mapping_t: the first of its passthrough_t says where the
// value goes instead (PASSTHROUGH_LEADS). Our own usage is described by indexes, see
// passthrough_own_usage(). Targets that need what only a reverse mapping has (the scroll
// axes, our own pages) get a map_source_t instead.
struct passthrough_t {
    uint32_t target;
    uint16_t list;                // in input_lists
    uint16_t own_index;           // PASSTHROUGH_OWN_INPUT: in our_inputs; PASSTHROUGH_OWN_ARRAY: usage - the range's first
    uint16_t first_device_usage;  // in device_out_usages
    uint8_t ndevice_usages;
    uint8_t report;  // in our_reports (low 4 bits); PASSTHROUGH_OWN_ARRAY: in our_array_range_usages (high 4 bits)
    uint8_t target_tlc;
    uint8_t layer_mask;
    uint8_t default_value;
    uint8_t flags;  // PASSTHROUGH_*
};

#define PASSTHROUGH_TARGET_RELATIVE (1 << 0)
#define PASSTHROUGH_TO_DEVICES (1 << 1)
#define PASSTHROUGH_SOURCE_RELATIVE (1 << 2)
#define PASSTHROUGH_SOURCE_BINARY (1 << 3)
#define PASSTHROUGH_FROM_HOST (1 << 4)  // our output to devices' outputs
#define PASSTHROUGH_LEADS (1 << 5)      // the target has no reverse mapping, this one has what it would
#define PASSTHROUGH_OWN_MASK (3 << 6)   // where the value goes, if PASSTHROUGH_LEADS and not to devices
#define PASSTHROUGH_OWN_NONE (0 << 6)
#define PASSTHROUGH_OWN_INPUT (1 << 6)
#define PASSTHROUGH_OWN_ARRAY (2 << 6)
#define PASSTHROUGH_OWN_DPAD (3 << 6)

// Tap and hold states are input states of their own, computed from the
// input at the start of each frame (tap is 1 for one frame when the input
// is released within the threshold, hold is 1 while it's held past it).
struct tap_hold_usage_t {
    const input_list_t* input;
    int32_t* tap_state;
    int32_t* hold_state;
    int32_t* tap_or_hold_state;
    uint64_t pressed_at;
};

// Toggles the sticky state's bits for the active layers when the trigger
// (the input, or its tap or hold state) is pressed.
struct sticky_usage_t {
    const input_list_t* trigger;
    int32_t* sticky_state;
    uint8_t layer_mask;
};

// Turns a sticky layer back off when its trigger is pressed while that layer is active.
struct sticky_layer_reset_t {
    const input_list_t* trigger;
    int32_t* sticky_state;
    uint8_t layer_mask;
    uint8_t layer;
};

// Where a device input comes from: root port, first and second level hub port
// and interface (USB interface number + 1), 4 bits each. In a mapping it says which
// inputs it takes (or which devices' outputs it goes to): 0 as the root port or the
// interface means all of them and 0 as both hub ports means any hub ports (the hub
// ports are matched as one), so 0 is everything.
static inline uint16_t port_path(uint8_t root_port, uint8_t hub_port1, uint8_t hub_port2, uint8_t interface) {
    return ((root_port & 0x0F) << 12) | ((hub_port1 & 0x0F) << 8) | ((hub_port2 & 0x0F) << 4) | (interface & 0x0F);
}

static inline bool port_path_matches(uint16_t spec, uint16_t path) {
    return (((spec & 0xF000) == 0) || ((spec & 0xF000) == (path & 0xF000))) &&
           (((spec & 0x0FF0) == 0) || ((spec & 0x0FF0) == (path & 0x0FF0))) &&
           (((spec & 0x000F) == 0) || ((spec & 0x000F) == (path & 0x000F)));
}

// Older configs had a single hub port number (0 = any).
static inline uint16_t legacy_hub_port_path(uint8_t hub_port) {
    return (hub_port != 0) ? port_path(1, hub_port, 0, 0) : 0;
}

struct connected_device_t {
    uint8_t dev_addr;
    uint16_t port;  // port path without the interface
    uint16_t vid;
    uint16_t pid;
};

struct usage_rle_t {
    uint32_t usage;
    uint32_t count;
    uint8_t tlc = 0;  // intern_tlc()
};

struct register_ptrs_t {
    int32_t* register_ptr;
    int32_t* state_ptr;
};

struct __attribute__((packed)) get_feature_t {
    uint8_t data[28];
    uint32_t crc32;
};

struct __attribute__((packed)) mapping_config10_t {
    uint32_t target_usage;
    uint32_t source_usage;
    int32_t scaling;  // * 1000
    uint8_t layer_mask;
    uint8_t flags;
};

struct __attribute__((packed)) mapping_config11_t {
    uint32_t target_usage;
    uint32_t source_usage;
    int32_t scaling;  // * 1000
    uint8_t layer_mask;
    uint8_t flags;
    uint8_t hub_ports = 0;
};

// A mapping as the config holds it (mapping_config11_t is how older configs had them).
struct __attribute__((packed)) mapping_config_t {
    uint32_t target_usage;
    uint32_t source_usage;
    int32_t scaling;  // * 1000
    uint8_t layer_mask;
    uint8_t flags;
    uint16_t source_port = 0;  // port_path(), 0 = any
    uint16_t target_port = 0;
    uint8_t source_tlc = 0;  // top-level collection the source input is in, intern_tlc(); 0 = any
    uint8_t target_tlc = 0;  // top-level collection of the target usage, intern_tlc()
};

// A usage in a macro: our output usage, its top-level collection (intern_tlc()) and
// the value it gets.
struct macro_usage_t {
    uint32_t usage;
    uint32_t tlc : 8;
    int32_t value : 24;  // always set it: a bit-field default needs C++20
};

#define MACRO_VALUE_MAX 0x7FFFFF

// A step can have a macro among its usages. That macro is played in its place, with
// its own step duration, and the step's other usages are held while it plays.

struct __attribute__((packed)) config_version_t {
    uint8_t version;
};

struct __attribute__((packed)) persist_config_v4_t {
    uint8_t version;
    uint8_t flags;
    uint32_t partial_scroll_timeout;
    uint32_t mapping_count;
    uint8_t interval_override;
};

struct __attribute__((packed)) persist_config_v5_t {
    uint8_t version;
    uint8_t flags;
    uint32_t partial_scroll_timeout;
    uint32_t mapping_count;
    uint8_t interval_override;
    uint32_t tap_hold_threshold;
};

typedef persist_config_v5_t persist_config_v6_t;

struct __attribute__((packed)) persist_config_v7_t {
    uint8_t version;
    uint8_t flags;
    uint32_t partial_scroll_timeout;
    uint32_t mapping_count;
    uint8_t interval_override;
    uint32_t tap_hold_threshold;
    uint8_t gpio_debounce_time_ms;
};

struct __attribute__((packed)) persist_config_v9_t {
    uint8_t version;
    uint8_t flags;
    uint32_t partial_scroll_timeout;
    uint32_t mapping_count;
    uint8_t interval_override;
    uint32_t tap_hold_threshold;
    uint8_t gpio_debounce_time_ms;
    uint8_t our_descriptor_number;
};

struct __attribute__((packed)) persist_config_v10_t {
    uint8_t version;
    uint8_t flags;
    uint32_t partial_scroll_timeout;
    uint32_t mapping_count;
    uint8_t interval_override;
    uint32_t tap_hold_threshold;
    uint8_t gpio_debounce_time_ms;
    uint8_t our_descriptor_number;
    uint8_t macro_entry_duration;
};

typedef persist_config_v10_t persist_config_v11_t;

#define QUIRK_FLAG_RELATIVE_MASK 0b10000000
#define QUIRK_FLAG_SIGNED_MASK 0b01000000
#define QUIRK_SIZE_MASK 0b00111111

struct __attribute__((packed)) quirk_t {
    uint16_t vendor_id;
    uint16_t product_id;
    uint8_t interface;
    uint8_t report_id;
    uint32_t usage;
    uint16_t bitpos;
    uint8_t size_flags;
};

// quirk_t is the legacy layout, this is what we keep.
struct __attribute__((packed)) tlc_quirk_t : quirk_t {
    uint8_t tlc = 0;  // intern_tlc(); 0 = none
};

struct __attribute__((packed)) persist_config_v12_t {
    uint8_t version;
    uint8_t flags;
    uint8_t unmapped_passthrough_layer_mask;
    uint32_t partial_scroll_timeout;
    uint16_t mapping_count;
    uint8_t interval_override;
    uint32_t tap_hold_threshold;
    uint8_t gpio_debounce_time_ms;
    uint8_t our_descriptor_number;
    uint8_t macro_entry_duration;
    uint16_t quirk_count;
};

typedef persist_config_v12_t persist_config_v13_t;

typedef persist_config_v13_t persist_config_v18_t;

typedef persist_config_v18_t persist_config_t;

struct __attribute__((packed)) crc32_t {
    uint32_t crc32;
};

struct __attribute__((packed)) macro_item_t {
    uint32_t usage;
};

enum class MutexId : int8_t {
    THEIR_USAGES,
    MACROS,
    EXPRESSIONS,
    QUIRKS,
    LOG,
    N
};

struct __attribute__((packed)) expr_val_t {
    uint32_t val;
};

enum class PersistConfigReturnCode : int8_t {
    UNKNOWN = 0,
    SUCCESS = 1,
    CONFIG_TOO_BIG = 2,
    FAILED = 3,
};

struct __attribute__((packed)) monitor_t {
    uint8_t enabled;
};

// Items of varying length, zeros after the last one. An item is a header byte
// followed by varints (like protobuf's):
// - port path, if MONITOR_HAS_PORT,
// - usage page and ID of the top-level collection, if MONITOR_HAS_TLC,
// - usage page, if MONITOR_HAS_PAGE,
// - usage ID,
// - value (zigzag encoded), if the header says MONITOR_VALUE_FOLLOWS.
// A port, top-level collection or usage page that's not there is the same as the
// previous item's, or 0 if it's the first one in the report.
struct __attribute__((packed)) monitor_report_t {
    uint8_t report_id;
    uint8_t items[63];
};

#define MONITOR_VALUE_MASK 0x03
#define MONITOR_END 0  // no more items in the report
#define MONITOR_VALUE_0 1
#define MONITOR_VALUE_1 2
#define MONITOR_VALUE_FOLLOWS 3
#define MONITOR_HAS_PORT (1 << 2)
#define MONITOR_HAS_PAGE (1 << 3)
#define MONITOR_HAS_TLC (1 << 4)
// The header and, at their longest, port, TLC page and ID, page, ID, value.
#define MONITOR_MAX_ITEM_SIZE (1 + 3 + 3 + 3 + 3 + 3 + 5)

#define LOG_TEXT_SIZE 62

struct __attribute__((packed)) log_report_t {
    uint8_t report_id;
    uint8_t type;              // LogType
    char text[LOG_TEXT_SIZE];  // zeros after it if it's shorter
};

struct __attribute__((packed)) uint16_val_t {
    uint16_t val;
};

#endif
