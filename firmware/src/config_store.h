#ifndef _CONFIG_STORE_H_
#define _CONFIG_STORE_H_

#include <stdint.h>

#include "types.h"

// The config's mappings, macros, expressions and quirks live in fixed storage. Mappings,
// macro items and expression ops share a limit, in units:
//
// - a mapping is 1 unit, 2 if it's tap, hold or sticky (it needs more state),
// - an expression op is 1/4,
// - a macro item (or entry) is 1/8.
//
// A config that's over the limit is rejected as a whole.
#ifndef CONFIG_UNITS
#define CONFIG_UNITS 256
#endif

// There are as many macros, expressions and registers as the config uses. These just
// keep a config from asking for ridiculous amounts of memory. They can be raised in custom
// builds, the config tool asks the device what they are.
#define MAX_MACROS 128
#define MAX_EXPRESSIONS 128
#define MAX_REGISTERS 256
#define MAX_QUIRKS 32
#define CUSTOM_DESCRIPTOR_MAX_SIZE 1024

#define MAPPING_FLAG_STICKY (1 << 0)
#define MAPPING_FLAG_TAP (1 << 1)
#define MAPPING_FLAG_HOLD (1 << 2)

template <typename T>
struct config_span_t {
    T* first;
    uint16_t n;

    T* begin() const { return first; }
    T* end() const { return first + n; }
    uint16_t size() const { return n; }
    bool empty() const { return n == 0; }
    T& operator[](uint16_t i) const { return first[i]; }
    T& back() const { return first[n - 1]; }
    T* data() const { return first; }
};

struct macro_entry_t {
    uint16_t first_item;
    uint16_t nitems;
};

extern macro_entry_t* config_macro_entries;
extern macro_usage_t* config_macro_items;
extern expr_elem_t* config_expr_ops;

// A macro's entries; each is a list of macro_usage_t.
struct macro_entries_t {
    uint16_t first = 0;
    uint16_t n = 0;

    struct iterator {
        uint16_t i;
        config_span_t<macro_usage_t> operator*() const { return { config_macro_items + config_macro_entries[i].first_item, config_macro_entries[i].nitems }; }
        iterator& operator++() {
            i++;
            return *this;
        }
        bool operator!=(const iterator& other) const { return i != other.i; }
    };

    uint16_t size() const { return n; }
    bool empty() const { return n == 0; }
    config_span_t<macro_usage_t> operator[](uint16_t i) const { return *iterator{ (uint16_t) (first + i) }; }
    iterator begin() const { return { first }; }
    iterator end() const { return { (uint16_t) (first + n) }; }
};

struct macro_t {
    macro_entries_t entries;
    uint16_t entry_duration = 0;  // 0 means 1ms
    bool repeating = false;
    bool valid = true;  // see validate_macros()

    bool empty() const {
        return entries.empty();
    }
};

struct expression_t {
    uint16_t first = 0;
    uint16_t n = 0;
};

// What the config has, by index. The ones past the end of what the config uses are empty.
struct macros_t {
    macro_t items[MAX_MACROS];
    uint16_t n = 0;

    uint16_t size() const { return n; }
    macro_t& operator[](uint16_t i) { return items[i]; }
    const macro_t& operator[](uint16_t i) const { return items[i]; }
    macro_t* begin() { return items; }
    macro_t* end() { return items + n; }
    const macro_t* begin() const { return items; }
    const macro_t* end() const { return items + n; }
};

struct expressions_t {
    expression_t items[MAX_EXPRESSIONS];
    uint16_t n = 0;

    struct iterator {
        const expressions_t* e;
        uint16_t i;
        config_span_t<expr_elem_t> operator*() const { return (*e)[i]; }
        iterator& operator++() {
            i++;
            return *this;
        }
        bool operator!=(const iterator& other) const { return i != other.i; }
    };

    uint16_t size() const { return n; }
    config_span_t<expr_elem_t> operator[](uint16_t i) const { return { config_expr_ops + items[i].first, items[i].n }; }
    iterator begin() const { return { this, 0 }; }
    iterator end() const { return { this, n }; }
};

struct custom_descriptor_t {
    uint8_t bytes[CUSTOM_DESCRIPTOR_MAX_SIZE];
    uint16_t n = 0;

    const uint8_t* data() const { return bytes; }
    uint16_t size() const { return n; }
    bool empty() const { return n == 0; }
};

extern config_span_t<mapping_config_t> config_mappings;
extern macros_t macros;
extern expressions_t expressions;
extern config_span_t<tlc_quirk_t> quirks;
extern custom_descriptor_t custom_descriptor;

// Fills the config storage from some input, which it goes through twice: first only to count
// (and check that it fits), then to fill. Everything else stays as it is until the second
// pass starts.
//
//     config_builder_t b;
//     read the input, calling b.add_mapping() etc.
//     if (b.start_fill()) {
//         read it again, the same way
//         b.finish();
//     }
class config_builder_t {
   public:
    bool start_fill();  // false if it's too big, then nothing changes
    void finish();

    uint32_t units() const;

    void add_mapping(const mapping_config_t& mapping);
    void add_quirk(const tlc_quirk_t& quirk);
    void set_custom_descriptor(const uint8_t* data, uint16_t len);

    // A macro's entries come between start_macro() and end_macro(), each entry's
    // items after its start_macro_entry().
    void start_macro();
    void start_macro_entry();
    void add_macro_item(const macro_usage_t& item);
    void end_macro(uint16_t index, uint16_t entry_duration, bool repeating);

    void start_expression();
    void add_expr_op(const expr_elem_t& op);
    void end_expression(uint16_t index);

   private:
    bool fill = false;
    bool over = false;
    uint16_t nmappings = 0;
    uint16_t nspecial_mappings = 0;
    uint16_t nquirks = 0;
    uint16_t nentries = 0;
    uint16_t nitems = 0;
    uint16_t nops = 0;
    uint16_t nmacros = 0;
    uint16_t nexpressions = 0;
    uint16_t macro_first_entry = 0;
    uint16_t expression_first_op = 0;
    void count_mappings_and_layout();
};

// Drops the empty macros and expressions at the end.
void config_drop_empty();

#endif
