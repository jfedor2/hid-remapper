#include "hardware_config.h"

#include <cstring>

#include <hardware/gpio.h>
#include <pb_decode.h>

#include "pio_usb.h"

#include "activity_led.h"
#include "config.pb.h"

#define HW_SLOT_A_OFFSET (992 * 1024)
#define HW_SLOT_B_OFFSET (996 * 1024)
#define HW_SLOT_SIZE 4096
#define HW_SLOT_MAGIC 0x31485248  // 'HRH1'

// GPIO masks elsewhere are 32 bits.
#define HW_GPIO_COUNT ((int) ((NUM_BANK0_GPIOS < 32) ? NUM_BANK0_GPIOS : 32))

#ifdef PICO_DEFAULT_PIO_USB_DP_PIN2
#define DEFAULT_DP_PIN2 PICO_DEFAULT_PIO_USB_DP_PIN2
#define DEFAULT_PORTS_2 1
#else
#define DEFAULT_DP_PIN2 -1
#define DEFAULT_PORTS_2 0
#endif
#ifdef PICO_DEFAULT_PIO_USB_DP_PIN3
#define DEFAULT_DP_PIN3 PICO_DEFAULT_PIO_USB_DP_PIN3
#define DEFAULT_PORTS_3 1
#else
#define DEFAULT_DP_PIN3 -1
#define DEFAULT_PORTS_3 0
#endif
#ifdef PICO_DEFAULT_PIO_USB_DP_PIN4
#define DEFAULT_DP_PIN4 PICO_DEFAULT_PIO_USB_DP_PIN4
#define DEFAULT_PORTS_4 1
#else
#define DEFAULT_DP_PIN4 -1
#define DEFAULT_PORTS_4 0
#endif
#ifdef PICO_DEFAULT_PIO_USB_VBUSEN_PIN
#define DEFAULT_VBUSEN_PIN PICO_DEFAULT_PIO_USB_VBUSEN_PIN
#else
#define DEFAULT_VBUSEN_PIN -1
#endif
#ifndef PICO_DEFAULT_PIO_USB_VBUSEN_STATE
#define PICO_DEFAULT_PIO_USB_VBUSEN_STATE 1
#endif
#ifdef PICO_DEFAULT_LED_PIN
#define DEFAULT_LED_PIN PICO_DEFAULT_LED_PIN
#else
#define DEFAULT_LED_PIN -1
#endif
#ifndef PICO_DEFAULT_LED_PIN_INVERTED
#define PICO_DEFAULT_LED_PIN_INVERTED 0
#endif

const hw_pins_t hw_defaults = {
    .usb_port_count = 1 + DEFAULT_PORTS_2 + DEFAULT_PORTS_3 + DEFAULT_PORTS_4,
    .usb_dp_pins = { PICO_DEFAULT_PIO_USB_DP_PIN, DEFAULT_DP_PIN2, DEFAULT_DP_PIN3, DEFAULT_DP_PIN4 },
    .vbus_enable_pin = DEFAULT_VBUSEN_PIN,
    .vbus_enable_active_high = PICO_DEFAULT_PIO_USB_VBUSEN_STATE != 0,
    .activity_led_pin = DEFAULT_LED_PIN,
    .activity_led_inverted = PICO_DEFAULT_LED_PIN_INVERTED != 0,
};

hw_pins_t hw_effective = hw_defaults;

static SlotPair slots(HW_SLOT_A_OFFSET, HW_SLOT_B_OFFSET, HW_SLOT_SIZE, HW_SLOT_MAGIC);

SlotPair& hardware_slots() {
    return slots;
}

// No pin used twice (D- counts as used), all in range, and none of the
// pins the debug UART uses.
static bool pins_valid(const hw_pins_t& pins) {
    uint32_t used = 0;
#ifdef PICO_DEFAULT_UART_TX_PIN
    used |= 1u << PICO_DEFAULT_UART_TX_PIN;
#endif
#ifdef PICO_DEFAULT_UART_RX_PIN
    used |= 1u << PICO_DEFAULT_UART_RX_PIN;
#endif
    auto use = [&used](int pin) {
        if (pin < 0) {
            return true;
        }
        if ((pin >= HW_GPIO_COUNT) || (used & (1u << pin))) {
            return false;
        }
        used |= 1u << pin;
        return true;
    };

    if ((pins.usb_port_count < 1) || (pins.usb_port_count > hardware_config_max_usb_ports())) {
        return false;
    }
    for (int i = 0; i < pins.usb_port_count; i++) {
        if ((pins.usb_dp_pins[i] < 0) || !use(pins.usb_dp_pins[i]) || !use(pins.usb_dp_pins[i] + 1)) {
            return false;
        }
    }
    return use(pins.vbus_enable_pin) && use(pins.activity_led_pin);
}

static bool pin_in_range(int32_t pin) {
    return (pin >= -1) && (pin < HW_GPIO_COUNT);
}

enum class ApplyResult {
    OK,
    INVALID,
    WRONG_BOARD,
};

static ApplyResult apply_overrides(const hid_remapper_HardwareConfig& m, hw_pins_t* out) {
    *out = hw_defaults;

    if (m.has_ws2812_pin || m.has_uart_tx_pin || m.has_uart_rx_pin || m.has_uart_cts_pin ||
        m.has_uart_rts_pin || m.has_i2c_sda_pin || m.has_i2c_scl_pin) {
        return ApplyResult::INVALID;  // not supported
    }

    bool any = m.has_usb_host_ports || m.has_vbus_enable_pin || m.has_vbus_enable_active_high ||
               m.has_activity_led_pin || m.has_activity_led_inverted;
    if (!any) {
        return ApplyResult::OK;
    }
    if (strncmp(m.board, REMAPPER_BOARD, sizeof(m.board)) != 0) {
        return ApplyResult::WRONG_BOARD;
    }

    if (m.has_usb_host_ports) {
        out->usb_port_count = m.usb_host_ports.dp_pins_count;
        for (int i = 0; i < HW_MAX_USB_PORTS; i++) {
            if (i < m.usb_host_ports.dp_pins_count) {
                if (m.usb_host_ports.dp_pins[i] >= HW_GPIO_COUNT) {
                    return ApplyResult::INVALID;
                }
                out->usb_dp_pins[i] = m.usb_host_ports.dp_pins[i];
            } else {
                out->usb_dp_pins[i] = -1;
            }
        }
    }
    if (m.has_vbus_enable_pin) {
        if (!pin_in_range(m.vbus_enable_pin)) {
            return ApplyResult::INVALID;
        }
        out->vbus_enable_pin = m.vbus_enable_pin;
    }
    if (m.has_vbus_enable_active_high) {
        out->vbus_enable_active_high = m.vbus_enable_active_high;
    }
    if (m.has_activity_led_pin) {
        if (!pin_in_range(m.activity_led_pin)) {
            return ApplyResult::INVALID;
        }
        out->activity_led_pin = m.activity_led_pin;
    }
    if (m.has_activity_led_inverted) {
        out->activity_led_inverted = m.activity_led_inverted;
    }

    return pins_valid(*out) ? ApplyResult::OK : ApplyResult::INVALID;
}

static bool decode(const uint8_t* data, uint32_t len, hid_remapper_HardwareConfig* m) {
    *m = hid_remapper_HardwareConfig_init_zero;
    pb_istream_t stream = pb_istream_from_buffer(data, len);
    return pb_decode(&stream, hid_remapper_HardwareConfig_fields, m);
}

bool hardware_config_valid(const uint8_t* data, uint32_t len) {
    hid_remapper_HardwareConfig m;
    hw_pins_t pins;
    return decode(data, len, &m) && (apply_overrides(m, &pins) == ApplyResult::OK);
}

void hardware_config_init() {
    slots.init();
    hw_effective = hw_defaults;

    hid_remapper_HardwareConfig m;
    hw_pins_t pins;
    // Overrides written for another build, or that don't validate, are
    // ignored but kept: flashing that build back brings them back.
    if (slots.has_persisted() &&
        decode(slots.running_data(), slots.running_length(), &m) &&
        (apply_overrides(m, &pins) == ApplyResult::OK)) {
        hw_effective = pins;
    }

    activity_led_set_pin(hw_effective.activity_led_pin, hw_effective.activity_led_inverted);
}

void hardware_config_apply_board() {
    // board_init() set up the default LED and VBUS enable pins.
    if ((hw_defaults.activity_led_pin >= 0) && (hw_effective.activity_led_pin != hw_defaults.activity_led_pin)) {
        gpio_deinit(hw_defaults.activity_led_pin);
    }
    if (hw_effective.activity_led_pin >= 0) {
        gpio_init(hw_effective.activity_led_pin);
        gpio_set_dir(hw_effective.activity_led_pin, GPIO_OUT);
        gpio_put(hw_effective.activity_led_pin, hw_effective.activity_led_inverted);  // off
    }

    if ((hw_defaults.vbus_enable_pin >= 0) && (hw_effective.vbus_enable_pin != hw_defaults.vbus_enable_pin)) {
        gpio_deinit(hw_defaults.vbus_enable_pin);
    }
    if (hw_effective.vbus_enable_pin >= 0) {
        gpio_init(hw_effective.vbus_enable_pin);
        gpio_set_dir(hw_effective.vbus_enable_pin, GPIO_OUT);
        gpio_put(hw_effective.vbus_enable_pin, hw_effective.vbus_enable_active_high);
    }
}

void hardware_config_add_host_ports() {
    for (int i = 1; i < hw_effective.usb_port_count; i++) {
        pio_usb_host_add_port(hw_effective.usb_dp_pins[i], PIO_USB_PINOUT_DPDM);
    }
}

void hardware_config_to_message(const hw_pins_t& pins, hid_remapper_HardwareConfig* m) {
    *m = hid_remapper_HardwareConfig_init_zero;
    strncpy(m->board, REMAPPER_BOARD, sizeof(m->board) - 1);
    m->has_usb_host_ports = true;
    m->usb_host_ports.dp_pins_count = pins.usb_port_count;
    for (int i = 0; i < pins.usb_port_count; i++) {
        m->usb_host_ports.dp_pins[i] = pins.usb_dp_pins[i];
    }
    m->has_vbus_enable_pin = true;
    m->vbus_enable_pin = pins.vbus_enable_pin;
    m->has_vbus_enable_active_high = true;
    m->vbus_enable_active_high = pins.vbus_enable_active_high;
    m->has_activity_led_pin = true;
    m->activity_led_pin = pins.activity_led_pin;
    m->has_activity_led_inverted = true;
    m->activity_led_inverted = pins.activity_led_inverted;
}

uint8_t hardware_config_max_usb_ports() {
    return (PIO_USB_ROOT_PORT_CNT < HW_MAX_USB_PORTS) ? PIO_USB_ROOT_PORT_CNT : HW_MAX_USB_PORTS;
}
