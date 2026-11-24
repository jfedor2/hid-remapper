#include "activity_led.h"

#include <hardware/gpio.h>
#include <hardware/timer.h>

// Flashes PICO_DEFAULT_LED_PIN when there's input. board_init() sets the pin up.

#ifndef PICO_DEFAULT_LED_PIN_INVERTED
#define PICO_DEFAULT_LED_PIN_INVERTED 0
#endif

#ifdef PICO_DEFAULT_LED_PIN
static int led_pin = PICO_DEFAULT_LED_PIN;
#else
static int led_pin = -1;
#endif
static bool led_inverted = PICO_DEFAULT_LED_PIN_INVERTED;

static bool led_state = false;
static uint64_t turn_led_off_after = 0;

void activity_led_set_pin(int pin, bool inverted) {
    led_pin = pin;
    led_inverted = inverted;
}

static void led_write(bool on) {
    if (led_pin >= 0) {
        gpio_put(led_pin, on != led_inverted);
    }
}

void activity_led_on() {
    led_state = true;
    led_write(true);
    turn_led_off_after = time_us_64() + 50000;
}

void activity_led_off_maybe() {
    if (led_state && (time_us_64() > turn_led_off_after)) {
        led_state = false;
        led_write(false);
    }
}
