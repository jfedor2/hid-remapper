#include "usb_config_descriptor.h"

#include <string.h>

#include <tusb.h>

const uint8_t* usb_config_descriptor(const our_descriptor_def_t* our, uint8_t boot_protocol, bool with_config_interface) {
    static uint8_t buffer[TUD_CONFIG_DESC_LEN + TUD_HID_INOUT_DESC_LEN + TUD_HID_DESC_LEN];
    uint16_t length = TUD_CONFIG_DESC_LEN;
    auto append = [&](const uint8_t* descriptor, uint16_t size) {
        memcpy(buffer + length, descriptor, size);
        length += size;
    };

    // BootProtocol's values are the interface protocol's.
    uint8_t protocol = boot_protocol;
    if (our->out_endpoint) {
        const uint8_t itf[] = { TUD_HID_INOUT_DESCRIPTOR(0, 0, protocol, our->descriptor_length, 0x02, 0x81, CFG_TUD_HID_EP_BUFSIZE, 1) };
        append(itf, sizeof(itf));
    } else {
        const uint8_t itf[] = { TUD_HID_DESCRIPTOR(0, 0, protocol, our->descriptor_length, 0x81, CFG_TUD_HID_EP_BUFSIZE, 1) };
        append(itf, sizeof(itf));
    }
    if (with_config_interface) {
        const uint8_t itf[] = { TUD_HID_DESCRIPTOR(1, 0, HID_ITF_PROTOCOL_NONE, config_report_descriptor_length, 0x83, CFG_TUD_HID_EP_BUFSIZE, 1) };
        append(itf, sizeof(itf));
    }

    const tusb_desc_configuration_t config = {
        .bLength = sizeof(tusb_desc_configuration_t),
        .bDescriptorType = TUSB_DESC_CONFIGURATION,
        .wTotalLength = length,
        .bNumInterfaces = (uint8_t) (with_config_interface ? 2 : 1),
        .bConfigurationValue = 1,
        .iConfiguration = 0,
        .bmAttributes = (uint8_t) (TU_BIT(7) | (our->remote_wakeup ? TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP : 0)),
        .bMaxPower = 100 / 2,  // 100 mA, in 2 mA units
    };
    memcpy(buffer, &config, sizeof(config));

    return buffer;
}
