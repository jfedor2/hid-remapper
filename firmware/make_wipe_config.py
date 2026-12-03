#!/usr/bin/env python3

# Makes wipe_config.uf2, which resets HID Remapper's configuration to the defaults
# without touching the firmware, when it's copied to the bootloader drive. It has a
# part for RP2040, RP2350 and nRF52840 boards each; every bootloader only writes
# the blocks of its own family.
#
# Erasing the config slots isn't enough: with no valid slot the firmware imports
# the pre-protobuf config, if there is one, so the old config would come back.
# It writes a valid empty config (which means all defaults) to slot A and erases
# the header of slot B. The pin overrides (HardwareConfig) and Bluetooth bonds
# aren't touched.
#
# Usage: make_wipe_config.py <output file>

import binascii
import struct
import sys

SLOT_SIZE = 16 * 1024
SECTOR_SIZE = 4096
SLOT_MAGIC = 0x31435248  # 'HRC1'

# Base address of the config partition, UF2 family ID.
PARTS = [
    (0x10000000 + 960 * 1024, 0xE48BFF56),  # RP2040
    # RP2350, the "absolute" family: data written as is, which is what we want here.
    (0x10000000 + 960 * 1024, 0xE48BFF57),
    # nRF52840 boards: remapper_config_partition in firmware-bluetooth/boards/*.overlay
    (0xE4000, 0xADA52840),
]


def config_sectors(base):
    """(address, data) of the first sector of each slot."""
    header = struct.pack("<IIII", SLOT_MAGIC, 1, 0, binascii.crc32(b""))
    header += struct.pack("<I", binascii.crc32(header))
    slot_a = header + b"\xff" * (SECTOR_SIZE - len(header))
    slot_b = b"\xff" * SECTOR_SIZE
    return [(base, slot_a), (base + SLOT_SIZE, slot_b)]


def make_uf2(sectors, family_id):
    pages = [
        (address + offset, data[offset : offset + 256])
        for address, data in sectors
        for offset in range(0, len(data), 256)
    ]
    blocks = b""
    for i, (address, page) in enumerate(pages):
        block = struct.pack(
            "<IIIIIIII",
            0x0A324655,  # magic 0
            0x9E5D5157,  # magic 1
            0x00002000,  # flags: family ID present
            address,
            len(page),
            i,
            len(pages),
            family_id,
        )
        block += page + b"\x00" * (476 - len(page))
        block += struct.pack("<I", 0x0AB16F30)  # magic end
        blocks += block
    return blocks


def main():
    with open(sys.argv[1], "wb") as f:
        for base, family_id in PARTS:
            f.write(make_uf2(config_sectors(base), family_id))


if __name__ == "__main__":
    main()
