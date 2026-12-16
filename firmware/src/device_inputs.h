#ifndef _DEVICE_INPUTS_H_
#define _DEVICE_INPUTS_H_

#include <stdint.h>


#include "types.h"

// The inputs of the devices' HID interfaces (and of our own output reports, see
// OUR_OUT_INTERFACE), packed, in a statically allocated pool. An interface's inputs are
// next to each other, sorted by report ID and usage. Unplugging moves the ones after it
// down, so there are never gaps.

// Our own inputs (the usages in our input reports) are in a separate array of the same
// entries. The built-in descriptors have up to 147.
#ifndef OUR_INPUTS_MAX
#define OUR_INPUTS_MAX 256
#endif

#ifndef DEVICE_INPUTS_MAX
#define DEVICE_INPUTS_MAX 768
#endif

struct packed_input_t {
    uint32_t usage;
    int32_t logical_minimum;
    int32_t logical_maximum;
    uint32_t index;  // for arrays; for D-pad directions made from a hat switch, index_mask
    uint16_t bitpos;
    uint16_t count;        // for arrays
    uint16_t range;        // for arrays/usage ranges: usage_maximum - usage + 1, 0 = not a range
    uint8_t size;
    uint8_t report_id;
    uint8_t tlc;
    uint8_t flags;  // DEVICE_INPUT_*
};

#define DEVICE_INPUT_RELATIVE (1 << 0)
#define DEVICE_INPUT_ARRAY (1 << 1)
#define DEVICE_INPUT_INDEX_MASK (1 << 2)

// One interface's inputs, or one report's.
struct device_inputs_t {
    const packed_input_t* first;
    const packed_input_t* last;  // one past
    const packed_input_t* begin() const { return first; }
    const packed_input_t* end() const { return last; }
    uint16_t size() const { return last - first; }
};

struct device_interface_t {
    uint16_t interface;
    uint16_t first;  // in the pool
    uint16_t count;
};

// The device interfaces we know about (interface is dev_addr << 8 | instance). An entry's
// index is the interface's number for the monitor's bit masks. Interfaces that don't fit
// are ignored.
#define MAX_INTERFACES 32
struct interface_info_t {
    uint16_t interface;
    uint16_t port;  // port_path(), 0 until device_connected_callback()
    bool used;
    bool has_report_id;
    bool ps_auth_reports;  // it has the feature reports that PS4 authentication uses
    uint16_t first_output;  // in the outputs pool
    uint16_t noutputs;
};
extern interface_info_t interfaces[MAX_INTERFACES];
// NULL if we don't know it.
interface_info_t* find_interface(uint16_t interface);
// Finds it or adds it. NULL if there's no room.
interface_info_t* add_interface(uint16_t interface);
// Whether our own descriptor's reports have IDs (OUR_OUT_INTERFACE isn't in interfaces).
extern bool our_out_has_report_id;

// The devices' outputs (usages in their output reports) and their output reports. What
// doesn't fit is ignored and logged.
#ifndef DEVICE_OUTPUTS_MAX
#define DEVICE_OUTPUTS_MAX 256
#endif
#ifndef OUT_REPORTS_MAX
#define OUT_REPORTS_MAX 48
#endif
#ifndef OUT_REPORT_BYTES_MAX
#define OUT_REPORT_BYTES_MAX 1536
#endif

struct device_output_t {
    uint32_t usage;
    uint16_t bitpos;
    uint8_t size;
    uint8_t report_id;
    uint8_t tlc;
};

struct out_report_t {
    uint16_t interface;
    uint16_t offset;  // in the buffers
    uint8_t report_id;
    uint8_t size;
};

// An interface's outputs, sorted by usage.
struct device_outputs_t {
    const device_output_t* first;
    const device_output_t* last;  // one past
    const device_output_t* begin() const { return first; }
    const device_output_t* end() const { return last; }
};
device_outputs_t device_outputs(const interface_info_t& info);

extern out_report_t out_reports[OUT_REPORTS_MAX];
extern uint8_t nout_reports;
const out_report_t* find_out_report(uint16_t interface, uint8_t report_id);
// What we're going to send and what we sent last.
uint8_t* out_report_data(const out_report_t& report);
uint8_t* out_report_prev(const out_report_t& report);
// Set when the outputs or the output reports change: pointers to the buffers aren't
// valid until the device rebuild makes them again (and clears this).
extern bool device_outputs_moved;

usage_def_t unpack_input(const packed_input_t& input);
packed_input_t pack_input(uint32_t usage, uint8_t report_id, const usage_def_t& usage_def);

// Where the descriptor parser puts what it finds: a fixed-size array of inputs
// (packed_input_t) or outputs (device_output_t), one per report ID and usage, in no
// particular order. What doesn't fit is counted in dropped.
template <typename T>
struct usage_list_t {
    T* items;
    uint16_t n;
    uint16_t room;
    uint32_t dropped;

    T* begin() { return items; }
    T* end() { return items + n; }
    T* find(uint8_t report_id, uint32_t usage) {
        for (uint16_t i = 0; i < n; i++) {
            if ((items[i].usage == usage) && (items[i].report_id == report_id)) {
                return &items[i];
            }
        }
        return NULL;
    }
    // Adds a zeroed one that isn't there yet. NULL if there's no room.
    T* add(uint8_t report_id, uint32_t usage) {
        if (n >= room) {
            dropped++;
            return NULL;
        }
        items[n] = T{};
        items[n].usage = usage;
        items[n].report_id = report_id;
        return &items[n++];
    }
    // Finds it, or adds a zeroed one.
    T* get(uint8_t report_id, uint32_t usage) {
        T* found = find(report_id, usage);
        return (found != NULL) ? found : add(report_id, usage);
    }
    void erase(T* item) {
        *item = items[--n];
    }
    void clear() {
        n = 0;
    }
};

typedef usage_list_t<packed_input_t> parsed_inputs_t;
typedef usage_list_t<device_output_t> parsed_outputs_t;

device_inputs_t device_inputs(uint16_t interface);
device_inputs_t device_inputs(uint16_t interface, uint8_t report_id);
// The interfaces that have inputs.
const device_interface_t* device_interfaces_begin();
const device_interface_t* device_interfaces_end();
void device_inputs_erase(uint16_t interface);
// The interface's inputs are made in the pool's free space: erase its old ones, fill the
// list, then commit it. Nothing else can change the pool in between (THEIR_USAGES).
parsed_inputs_t device_inputs_start(uint16_t interface);
void device_inputs_commit(uint16_t interface, parsed_inputs_t& inputs);
// For the config tool: how many entries there are and how many are used.
uint16_t device_inputs_used();

#endif
