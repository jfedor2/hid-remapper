// config_storage platform hooks for nRF52840/nRF54L. The slots are in the
// remapper_config_partition (see the board overlays). Flash (RRAM on the
// nRF54L) is memory mapped, so the slots are read in place.

#include <inttypes.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/logging/log.h>
#include <zephyr/storage/flash_map.h>

#include "config_storage.h"

LOG_MODULE_REGISTER(storage, LOG_LEVEL_INF);

#define CONFIG_PARTITION DT_NODELABEL(remapper_config_partition)
#define CONFIG_PARTITION_OFFSET DT_REG_ADDR(CONFIG_PARTITION)
#define CONFIG_PARTITION_SIZE DT_REG_SIZE(CONFIG_PARTITION)

static const struct device* flash_dev = DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));

void storage_erase_sector(uint32_t offset) {
    int err = flash_erase(flash_dev, offset, STORAGE_SECTOR_SIZE);
    if (err) {
        LOG_ERR("flash_erase(0x%" PRIx32 ") failed: %d", offset, err);
    }
}

void storage_program_page(uint32_t offset, const uint8_t* data) {
    int err = flash_write(flash_dev, offset, data, STORAGE_PAGE_SIZE);
    if (err) {
        LOG_ERR("flash_write(0x%" PRIx32 ") failed: %d", offset, err);
    }
}

const uint8_t* storage_read_ptr(uint32_t offset) {
    return (const uint8_t*) (DT_REG_ADDR(DT_CHOSEN(zephyr_flash)) + offset);
}

bool storage_area_writable(uint32_t offset, uint32_t size) {
    return device_is_ready(flash_dev) &&
           (offset >= CONFIG_PARTITION_OFFSET) &&
           (offset + size <= CONFIG_PARTITION_OFFSET + CONFIG_PARTITION_SIZE);
}
