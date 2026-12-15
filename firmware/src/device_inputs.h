#ifndef _DEVICE_INPUTS_H_
#define _DEVICE_INPUTS_H_

#include <stdint.h>

#include <unordered_map>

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

usage_def_t unpack_input(const packed_input_t& input);
// Packs the inputs into an array, sorted by report ID and usage. Returns how many didn't fit.
uint32_t pack_inputs(packed_input_t* inputs, uint16_t room, const std::unordered_map<uint8_t, std::unordered_map<uint32_t, usage_def_t>>& usage_map, uint16_t* npacked);

device_inputs_t device_inputs(uint16_t interface);
device_inputs_t device_inputs(uint16_t interface, uint8_t report_id);
// The interfaces that have inputs.
const device_interface_t* device_interfaces_begin();
const device_interface_t* device_interfaces_end();
void device_inputs_erase(uint16_t interface);
// Replaces the interface's inputs. Returns how many didn't fit.
uint32_t device_inputs_set(uint16_t interface, const std::unordered_map<uint8_t, std::unordered_map<uint32_t, usage_def_t>>& usage_map);
// For the config tool: how many entries there are and how many are used.
uint16_t device_inputs_used();

#endif
