
#include <bsp/board_api.h>
#include <tusb.h>

#ifdef ADC_ENABLED
#include <hardware/adc.h>
#endif
#include <hardware/flash.h>
#include <hardware/gpio.h>
#include <hardware/watchdog.h>
#include <pico/bootrom.h>
#include <pico/mutex.h>
#include <pico/platform.h>
#include <pico/stdio.h>
#include <pico/unique_id.h>

#ifdef PICO_DEFAULT_PIO_USB_DP_PIN2
#include "pio_usb.h"
#endif

#include "activity_led.h"
#include "config.h"
#include "config_pb.h"
#include "git_describe.h"
#ifdef HW_PIN_OVERRIDES
#include "hardware_config.h"
#endif
#include "crc.h"
#include "descriptor_parser.h"
#include "globals.h"
#include "i2c.h"
#include "mcp4651.h"
#include "message_log.h"
#include "our_descriptor.h"
#include "our_gpio.h"
#include "malloc_guard.h"
#include "platform.h"
#include "remapper.h"
#include "tick.h"

// RP2350 UF2s wipe the last sector of flash every time
// because of RP2350-E10 errata mitigation. So we put
// the config one sector down.
#if PICO_RP2350
#define CONFIG_OFFSET_IN_FLASH (PICO_FLASH_SIZE_BYTES - PERSISTED_CONFIG_SIZE - 4096)
#else
#define CONFIG_OFFSET_IN_FLASH (PICO_FLASH_SIZE_BYTES - PERSISTED_CONFIG_SIZE)
#endif

#define FLASH_CONFIG_IN_MEMORY (((uint8_t*) XIP_BASE) + CONFIG_OFFSET_IN_FLASH)

#define ADC_USAGE_PAGE 0xFFF80000

uint64_t next_print = 0;

mutex_t mutexes[(uint8_t) MutexId::N];

#ifdef ADC_ENABLED
uint16_t prev_adc_state[NADCS] = { 0 };
#endif

void print_stats_maybe() {
    uint64_t now = time_us_64();
    if (now > next_print) {
        print_stats();
        while (next_print < now) {
            next_print += 1000000;
        }
    }
}

void tud_sof_cb(uint32_t frame_count) {
    sof_callback();
}

bool do_send_report(uint8_t interface, const uint8_t* report_with_id, uint8_t len) {
    if (tud_suspended() &&
        (our_descriptor->should_cause_wakeup != nullptr) &&
        our_descriptor->should_cause_wakeup(report_with_id[0], report_with_id + 1, len - 1)) {
        tud_remote_wakeup();
    } else {
        tud_hid_n_report(interface, report_with_id[0], report_with_id + 1, len - 1);
    }
    return true;  // XXX?
}

#ifdef ADC_ENABLED
void adc_pins_init() {
    adc_init();
    for (int n = 26; n < 26 + NADCS; n++) {
        adc_gpio_init(n);
    }

#ifdef PICO_SMPS_MODE_PIN
    // (This only does anything on a Pico, but won't hurt on custom board v8.)
    gpio_init(PICO_SMPS_MODE_PIN);
    gpio_set_dir(PICO_SMPS_MODE_PIN, GPIO_OUT);
    gpio_put(PICO_SMPS_MODE_PIN, true);
#endif
}
#endif

#ifdef ADC_ENABLED
bool read_adc() {
    bool changed = false;
    for (int i = 0; i < NADCS; i++) {
        adc_select_input(i);
        uint16_t state = adc_read();
        if (state != prev_adc_state[i]) {
            changed = true;
            prev_adc_state[i] = state;
        }
        uint32_t usage = ADC_USAGE_PAGE | i;
        set_input_state(usage, state, state >> 4);
        if (monitor_enabled) {
            monitor_usage(usage, state, 0);
        }
    }
    return changed;
}
#endif

void reset_to_bootloader() {
    reset_usb_boot(0, 0);
}

void reset_device() {
    watchdog_reboot(0, 0, 0);
}

// Watchdog scratch registers survive a reboot, but not a power cycle. The SDK
// uses 4 to 7.
#define UNLOCK_FLAG_MAGIC 0x4C4F434B

void reboot_unlocked() {
    watchdog_hw->scratch[0] = UNLOCK_FLAG_MAGIC;
    watchdog_reboot(0, 0, 0);
}

bool take_unlock_flag() {
    bool set = (watchdog_hw->scratch[0] == UNLOCK_FLAG_MAGIC);
    watchdog_hw->scratch[0] = 0;
    return set;
}

void pair_new_device() {
}

void clear_bonds() {
}

void my_mutexes_init() {
    for (int i = 0; i < (int8_t) MutexId::N; i++) {
        mutex_init(&mutexes[i]);
    }
}

void my_mutex_enter(MutexId id) {
    mutex_enter_blocking(&mutexes[(uint8_t) id]);
}

void my_mutex_exit(MutexId id) {
    mutex_exit(&mutexes[(uint8_t) id]);
}

uint64_t get_time() {
    return time_us_64();
}

uint64_t get_unique_id() {
    pico_unique_board_id_t unique_id;
    pico_get_unique_board_id(&unique_id);
    uint64_t ret = 0;
    for (int i = 0; i < 8; i++) {
        ret |= (uint64_t) unique_id.id[7 - i] << (8 * i);
    }
    return ret;
}

int main() {
    my_mutexes_init();
#ifdef HW_PIN_OVERRIDES
    hardware_config_init();
#endif
    gpio_pins_init();
#ifdef I2C_ENABLED
    our_i2c_init();
#endif
#ifdef ADC_ENABLED
    adc_pins_init();
#endif
    tick_init();
    config_pb_init(FLASH_CONFIG_IN_MEMORY);
    if ((our_descriptor_number == CUSTOM_DESCRIPTOR_NUMBER) && !activate_custom_descriptor()) {
        our_descriptor_number = 0;
    }
    our_descriptor = get_our_descriptor(our_descriptor_number);
    our_boot_protocol = boot_protocol;
    parse_our_descriptor();
    set_mapping_from_config();
    board_init();
#ifdef HW_PIN_OVERRIDES
    hardware_config_apply_board();
#endif
    extra_init();
    tusb_init();
#ifdef HW_PIN_OVERRIDES
    hardware_config_add_host_ports();
#else
#ifdef PICO_DEFAULT_PIO_USB_DP_PIN2
    pio_usb_host_add_port(PICO_DEFAULT_PIO_USB_DP_PIN2, PIO_USB_PINOUT_DPDM);
#endif
#ifdef PICO_DEFAULT_PIO_USB_DP_PIN3
    pio_usb_host_add_port(PICO_DEFAULT_PIO_USB_DP_PIN3, PIO_USB_PINOUT_DPDM);
#endif
#ifdef PICO_DEFAULT_PIO_USB_DP_PIN4
    pio_usb_host_add_port(PICO_DEFAULT_PIO_USB_DP_PIN4, PIO_USB_PINOUT_DPDM);
#endif
#endif
    stdio_init_all();
    printf("HID Remapper %s %s\n", REMAPPER_BOARD, GIT_DESCRIBE);

    next_print = time_us_64() + 1000000;

    malloc_guard_arm();
    while (true) {
        malloc_guard_report();
        bool tick;
        bool new_report;
        read_report(&new_report, &tick);
        if (new_report) {
            activity_led_on();
        }
        if (their_descriptor_updated) {
            update_their_descriptor_derivates();
            their_descriptor_updated = false;
        }
        if (tick) {
            bool gpio_state_changed = read_gpio(time_us_64());
            if (gpio_state_changed) {
                activity_led_on();
            }
#ifdef ADC_ENABLED
            read_adc();
#endif
            process_mapping();
            config_pb_mapping_processed();
            write_gpio();
#ifdef MCP4651_ENABLED
            mcp4651_write();
#endif
        }
        tud_task();
        if (boot_protocol_updated) {
            parse_our_descriptor();
            boot_protocol_updated = false;
            config_updated = true;
        }
        if (resume_pending) {
            resume_pending = false;
            suspended = false;
        }
        if (config_updated) {
            bool fits = set_mapping_from_config();
            config_updated = false;
            config_pb_mappings_set(fits);
        }
        if (set_gpio_dir_pending && !suspended) {
            set_gpio_dir();
            set_gpio_dir_pending = false;
        }
        if (tud_hid_n_ready(0) || tud_suspended()) {
            send_report(do_send_report);
        }
        if (tud_hid_n_ready(1)) {
            send_log_report(do_send_report);
        }
        if (monitor_enabled && tud_hid_n_ready(1)) {
            send_monitor_report(do_send_report);
        }
        if (our_descriptor->main_loop_task != nullptr) {
            our_descriptor->main_loop_task();
        }
        send_out_report();

        print_stats_maybe();

        activity_led_off_maybe();
    }

    return 0;
}
