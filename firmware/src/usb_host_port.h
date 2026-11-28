#ifndef _USB_HOST_PORT_H_
#define _USB_HOST_PORT_H_

#include "tusb.h"
#include "types.h"

// The root port and the first two levels of hub ports a USB device is on,
// as a port_path() without the interface.
static inline uint16_t usb_device_port(uint8_t dev_addr) {
    uint8_t hub_ports[8];  // from the device up
    uint8_t levels = 0;
    tuh_bus_info_t bus_info = {};
    uint8_t addr = dev_addr;
    while (tuh_bus_info_get(addr, &bus_info) && (bus_info.hub_addr != 0) && (levels < sizeof(hub_ports))) {
        hub_ports[levels++] = bus_info.hub_port;
        addr = bus_info.hub_addr;
    }
    // PIO-USB root ports are rhport 1, 2, ...; the native USB port is rhport 0.
    uint8_t root_port = (bus_info.rhport == 0) ? 1 : bus_info.rhport;
    return port_path(root_port, (levels >= 1) ? hub_ports[levels - 1] : 0, (levels >= 2) ? hub_ports[levels - 2] : 0, 0);
}

// The interface position of a port_path() for a USB interface number.
static inline uint8_t usb_interface_port(uint8_t itf_num) {
    return (itf_num < 15) ? (itf_num + 1) : 15;
}

#endif
