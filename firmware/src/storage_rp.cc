// config_storage platform hooks for RP2040/RP2350.

#include <cinttypes>
#include <cstdio>

#include <hardware/flash.h>
#include <hardware/sync.h>
#include <pico/platform.h>

#include "config_storage.h"

extern char __flash_binary_end;

void storage_erase_sector(uint32_t offset) {
#if !PICO_COPY_TO_RAM
    uint32_t ints = save_and_disable_interrupts();
#endif
    flash_range_erase(offset, STORAGE_SECTOR_SIZE);
#if !PICO_COPY_TO_RAM
    restore_interrupts(ints);
#endif
}

void storage_program_page(uint32_t offset, const uint8_t* data) {
#if !PICO_COPY_TO_RAM
    uint32_t ints = save_and_disable_interrupts();
#endif
    flash_range_program(offset, data, STORAGE_PAGE_SIZE);
#if !PICO_COPY_TO_RAM
    restore_interrupts(ints);
#endif
}

const uint8_t* storage_read_ptr(uint32_t offset) {
    return (const uint8_t*) XIP_BASE + offset;
}

bool storage_area_writable(uint32_t offset, uint32_t size) {
    uint32_t image_end = (uint32_t) (uintptr_t) &__flash_binary_end - XIP_BASE;
    if (image_end > offset) {
        printf("firmware image (%" PRIu32 " bytes) overlaps config storage at %" PRIu32 ", not writing it!\n", image_end, offset);
        return false;
    }
    return (offset + size) <= PICO_FLASH_SIZE_BYTES;
}
