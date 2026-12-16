#ifndef _DESCRIPTOR_PARSER_H_
#define _DESCRIPTOR_PARSER_H_

#include <stdint.h>

#ifdef __cplusplus

#include "device_inputs.h"
#include "types.h"

enum class ReportType : uint8_t {
    INPUT,
    OUTPUT,
    FEATURE,
};

// Adds the inputs and outputs to the lists (outputs can be inputs or device outputs),
// and marks the report IDs that have features (256 bits). Any of them can be NULL.
// The caller holds THEIR_USAGES.
template <typename OUT>
void parse_descriptor(
    parsed_inputs_t* inputs,
    usage_list_t<OUT>* outputs,
    uint32_t* feature_report_ids,
    bool& has_report_id,
    const uint8_t* report_descriptor,
    int len);

// The reports the last parse_descriptor() found, and their sizes.
struct parsed_report_t {
    ReportType type;
    uint8_t report_id;
    uint16_t bits;
};
#ifndef PARSED_REPORTS_MAX
#define PARSED_REPORTS_MAX 64
#endif
extern parsed_report_t parsed_reports[PARSED_REPORTS_MAX];
extern uint16_t nparsed_reports;

extern "C" {
#endif

bool validate_custom_descriptor(const uint8_t* descriptor, int len);

void parse_descriptor(uint16_t vendor_id, uint16_t product_id, const uint8_t* report_descriptor, int len, uint16_t interface, uint8_t itf_num);
void clear_descriptor_data(uint8_t dev_addr);

#ifdef __cplusplus
}
#endif

#endif
