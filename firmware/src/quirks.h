#ifndef _QUIRKS_H_
#define _QUIRKS_H_

#include <stdint.h>
#include "device_inputs.h"
#include "types.h"

void apply_quirks(uint16_t vendor_id, uint16_t product_id, parsed_inputs_t& inputs, const uint8_t* report_descriptor, int len, uint8_t itf_num);

// { normalized usage, Stadia controller usage }
// Declared with its size so that sizeof works in other files.
extern const uint32_t stadia_mapping[16][2];

#endif
