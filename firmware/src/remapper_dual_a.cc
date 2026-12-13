#include <cstdio>
#include <cstring>

#include "pico/time.h"

#include "descriptor_parser.h"
#include "dual.h"
#include "interval_override.h"
#include "remapper.h"
#include "serial.h"
#include "tick.h"

// for PIN_SWDCLK and PIN_SWDIO (the board's, or the defaults): A is wired to B's SWD,
// which the combined UF2's flash_b_side.cc uses to flash B, so they're not GPIO pins
extern "C" {
#include "pico_debug/swd.h"
}

void send_b_init() {
    b_init_t msg;
    msg.interval_override = interval_override;
    serial_write((uint8_t*) &msg, sizeof(msg));
}

// B's USB host controller only sends SOFs while a device is connected, so when none have
// come for this long, we generate the ticks ourselves.
#define SOF_TIMEOUT_US 3000

static volatile uint32_t last_sof_us = 0;
static repeating_timer_t fallback_tick_timer;

static int64_t tick_timer_callback(alarm_id_t id, void* user_data) {
    set_tick_pending();
    return 0;
}

static bool fallback_tick_timer_callback(repeating_timer_t* timer) {
    if (time_us_32() - last_sof_us > SOF_TIMEOUT_US) {
        set_tick_pending();
    }
    return true;
}

bool serial_callback(const uint8_t* data, uint16_t len) {
    bool ret = false;
    switch ((DualCommand) data[0]) {
        case DualCommand::DEVICE_CONNECTED: {
            device_connected_t* msg = (device_connected_t*) data;
            parse_descriptor(msg->vid, msg->pid, msg->report_descriptor, len - sizeof(device_connected_t), (uint16_t) (msg->dev_addr << 8) | msg->interface, msg->itf_num);
            device_connected_callback((uint16_t) (msg->dev_addr << 8) | msg->interface, msg->vid, msg->pid, msg->port);
            break;
        }
        case DualCommand::DEVICE_DISCONNECTED: {
            device_disconnected_t* msg = (device_disconnected_t*) data;
            device_disconnected_callback(msg->dev_addr);
            break;
        }
        case DualCommand::REPORT_RECEIVED: {
            report_received_t* msg = (report_received_t*) data;
            handle_received_report(msg->report, len - sizeof(report_received_t), (uint16_t) (msg->dev_addr << 8) | msg->interface);
            ret = true;
            break;
        }
        case DualCommand::REQUEST_B_INIT:
            send_b_init();
            break;
        case DualCommand::START_OF_FRAME:
            last_sof_us = time_us_32();
            add_alarm_in_us(300, tick_timer_callback, NULL, true);
            break;
        case DualCommand::GET_FEATURE_RESPONSE: {
            get_feature_response_t* msg = (get_feature_response_t*) data;
            handle_get_report_response((uint16_t) (msg->dev_addr << 8) | msg->interface, msg->report_id, msg->report, len - sizeof(get_feature_response_t));
            break;
        }
        case DualCommand::SET_FEATURE_COMPLETE: {
            set_feature_complete_t* msg = (set_feature_complete_t*) data;
            handle_set_report_complete((uint16_t) (msg->dev_addr << 8) | msg->interface, msg->report_id);
            break;
        }
        case DualCommand::MIDI_RECEIVED: {
            midi_received_t* msg = (midi_received_t*) data;
            handle_received_midi(msg->dev_addr, msg->msg);
            ret = true;
            break;
        }
        case DualCommand::MIDI_CONNECTED: {
            midi_connected_t* msg = (midi_connected_t*) data;
            midi_device_connected(msg->dev_addr, msg->vid, msg->pid, msg->port);
            break;
        }
        case DualCommand::MIDI_DISCONNECTED: {
            midi_disconnected_t* msg = (midi_disconnected_t*) data;
            midi_device_disconnected(msg->dev_addr);
            break;
        }
        default:
            break;
    }

    return ret;
}

void extra_init() {
    serial_init();
    // If only A restarted (a reset mapping, a reboot command, new A firmware), B still has
    // its devices mounted and won't tell us about them again. Restarting B makes it start
    // over: it asks for B_INIT and sends DEVICE_CONNECTED for everything it finds.
    restart_t msg;
    serial_write((uint8_t*) &msg, sizeof(msg));
    add_repeating_timer_us(-1000, fallback_tick_timer_callback, NULL, &fallback_tick_timer);
}

uint32_t get_gpio_valid_pins_mask() {
    return GPIO_VALID_PINS_BASE & ~(
#ifdef PICO_DEFAULT_UART_TX_PIN
                                      (1 << PICO_DEFAULT_UART_TX_PIN) |
#endif
#ifdef PICO_DEFAULT_UART_RX_PIN
                                      (1 << PICO_DEFAULT_UART_RX_PIN) |
#endif
                                      (1 << PIN_SWDIO) |
                                      (1 << PIN_SWDCLK) |
                                      (1 << SERIAL_TX_PIN) |
                                      (1 << SERIAL_RX_PIN) |
                                      (1 << SERIAL_CTS_PIN) |
                                      (1 << SERIAL_RTS_PIN));
}

void read_report(bool* new_report, bool* tick) {
    *new_report = serial_read(serial_callback);
    *tick = get_and_clear_tick_pending();
}

void interval_override_updated() {
    restart_t msg;
    serial_write((uint8_t*) &msg, sizeof(msg));
}

uint8_t buffer[64 + sizeof(send_out_report_t)];

void queue_out_report(uint16_t interface, uint8_t report_id, const uint8_t* report, uint8_t len) {
    // XXX
    // This is called from process_mapping() so we probably shouldn't be writing directly
    // to serial here, as it can block.
    send_out_report_t* msg = (send_out_report_t*) buffer;
    msg->command = DualCommand::SEND_OUT_REPORT;
    msg->dev_addr = interface >> 8;
    msg->interface = interface & 0xFF;
    msg->report_id = report_id;
    memcpy(msg->report, report, len);
    serial_write((uint8_t*) msg, len + sizeof(send_out_report_t));
}

void queue_set_feature_report(uint16_t interface, uint8_t report_id, const uint8_t* report, uint8_t len) {
    set_feature_report_t* msg = (set_feature_report_t*) buffer;
    msg->command = DualCommand::SET_FEATURE_REPORT;
    msg->dev_addr = interface >> 8;
    msg->interface = interface & 0xFF;
    msg->report_id = report_id;
    memcpy(msg->report, report, len);
    serial_write((uint8_t*) msg, len + sizeof(set_feature_report_t));
}

void queue_get_feature_report(uint16_t interface, uint8_t report_id, uint8_t len) {
    get_feature_report_t* msg = (get_feature_report_t*) buffer;
    msg->command = DualCommand::GET_FEATURE_REPORT;
    msg->dev_addr = interface >> 8;
    msg->interface = interface & 0xFF;
    msg->report_id = report_id;
    msg->len = len;
    serial_write((uint8_t*) msg, sizeof(get_feature_report_t));
}

void send_out_report() {
}

void sof_callback() {
}
