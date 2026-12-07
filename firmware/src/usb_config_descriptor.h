#ifndef _USB_CONFIG_DESCRIPTOR_H_
#define _USB_CONFIG_DESCRIPTOR_H_

#include <stdint.h>

#include "our_descriptor.h"

// The USB configuration descriptor (with the interface and endpoint descriptors) for
// one of our descriptors, with a boot protocol (BootProtocol) and with or without the
// configuration interface.
const uint8_t* usb_config_descriptor(const our_descriptor_def_t* our, uint8_t boot_protocol, bool with_config_interface);

#endif
