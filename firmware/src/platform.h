#ifndef _PLATFORM_H_
#define _PLATFORM_H_

#include <stdint.h>
#include <types.h>

void reset_to_bootloader();
void reset_device();
// Reboots with a flag that's still there after the reboot, so that the configuration
// interface is there even if it's locked. take_unlock_flag() clears it, so it's only
// there for one boot.
void reboot_unlocked();
bool take_unlock_flag();
void pair_new_device();
void clear_bonds();
void flash_b_side();

void my_mutexes_init();
void my_mutex_enter(MutexId id);
void my_mutex_exit(MutexId id);

uint64_t get_time();
uint64_t get_unique_id();

uint32_t get_gpio_valid_pins_mask();
void set_gpio_inout_masks(uint32_t in_mask, uint32_t out_mask);

#endif
