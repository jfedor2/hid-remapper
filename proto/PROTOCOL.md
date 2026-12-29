# Config transfer and storage

How the configuration is stored on the device and how configuration tools read and write it. The firmware side is in `firmware/src/config_pb*.cc` and `config_storage.cc`, the web config tool's in `config-tool-web/`, with protobufjs, and `config-tool/pb_config.py` is a command-line client.

The config is a single `Config` message ([config.proto](config.proto)). The firmware stores exactly the bytes it sends and receives. `DeviceInfo` is a separate read-only message. `HardwareConfig` (pin overrides) is stored apart from `Config`. Other commands are for actions.

## Framing

The config feature report on `REPORT_ID_CONFIG` is 63 bytes. With the report ID that makes 64, which fits TinyUSB's `CFG_TUD_HID_EP_BUFSIZE` and a single EP0 packet (a 64-byte report would be 65 and stall).

| | bytes |
|---|---|
| framing version | 1 |
| command | 1 |
| data | 57 |
| crc32 | 4 |

Responses (GET_REPORT after a command) are `data[59] + crc32`.

The framing version is 19. Firmware before the protobuf config had a 32-byte report whose first byte was the config version, up to 18, and the CRC at offset 28. The firmware tells the two apart by that first byte, not by the report length: when the descriptor says 63, Chrome on Windows pads shorter reports to 63 bytes, while Linux and macOS pass them through unchanged.

- **Older tools with this firmware:** only the old `GET_CONFIG` is answered, in the old layout: version byte 19, CRC over bytes 0–27 at offset 28, the rest zero (padded to 63 bytes). The web config tool of that time tries every version from 18 down, and when none matches, it says that the firmware might be newer than it supports. The old Python tools in `config-tool/` check the version the same way and point to `pb_config.py`.
- **The web config tool with older firmware:** `READ_BEGIN` gets no valid answer (or the browser refuses to send a 63-byte report to a device whose descriptor says 32). The tool then tries the old `GET_CONFIG`, and if the firmware answers it, offers to restart the device in firmware flashing mode and links to the matching `vN/` copy of the tool.

## Commands

Action commands have the same ids as before the protobuf config: `RESET_INTO_BOOTSEL`, `SUSPEND`, `RESUME`, `PAIR_NEW_DEVICE`, `CLEAR_BONDS`, `SET_MONITOR_ENABLED`. The monitor's reports are described [below](#monitor-reports).

Everything else is a blob transfer. A blob id selects what's transferred: `0` = Config (read/write), `1` = DeviceInfo (read-only), `2` = HardwareConfig (read/write).

| command | id | request data | response data |
|---|---|---|---|
| `READ_BEGIN` | 30 | `u8 blob_id` | `u8 status, u32 length, u32 crc32` |
| `READ_CHUNK` | 31 | `u32 offset` | `u8 data[59]` (the tool trims the last chunk using `length`); no response if the offset is past the end |
| `WRITE_BEGIN` | 32 | `u8 blob_id, u32 length` | `u8 status` |
| `WRITE_CHUNK` | 33 | `u32 offset, u8 len, u8 data[52]` | `u8 status` |
| `WRITE_COMMIT` | 34 | `u32 crc32, u8 flags` (bit 0: persist) | `u8 status`, possibly late (see below) |
| `PERSIST` | 35 | | `u8 status`, possibly late (see below) |
| `REBOOT` | 36 | | none (the device restarts after about 100 ms) |
| `SET_REGISTERS` | 37 | up to 9 × `u16 register, i32 value` | none |

All values are little-endian. Action commands have no response.

- Status values: `0` UNKNOWN (so an all-zero response never reads as success), `1` OK, `2` BAD_BLOB_ID, `3` TOO_BIG, `4` BAD_OFFSET, `5` CRC_MISMATCH, `6` DECODE_ERROR (doesn't decode, or doesn't validate, e.g. an index out of range or an unsupported field), `7` INVALID, `8` READ_ONLY, `9` NOTHING_TO_PERSIST, `10` NOT_WRITABLE, `11` BAD_COMMAND (unknown command, or the report's CRC didn't match), `12` NEWER_VERSION (the config's `config_version` is higher than the firmware knows), `13` CONFIG_TOO_BIG (more mappings, macros, expressions or quirks than there's room for).
- `DeviceInfo` is encoded into a 2 KB RAM buffer at `READ_BEGIN(1)`. If the usage lists don't fit, they're cut short and `usage_lists_truncated` is set. It also lists the connected devices (port and VID:PID); the web config tool shows them at the top of the monitor tab and polls `DeviceInfo` every 2 s while that tab is open.
- `HardwareConfig` (blob id 2) is only in builds that support it (`FEATURE_HARDWARE_CONFIG`); others answer BAD_BLOB_ID.
- `SET_REGISTERS` lets the host change registers while the config runs, for example to switch layers depending on the application in focus. Registers are numbered from 1, and an entry with register 0 is skipped. Values are as expressions see them, so 1000 is 1. Registers the running config doesn't use (see `DeviceInfo.max_registers` for the limit) are ignored. The values aren't stored: they're cleared when a config is applied, and at boot.
- **Late answers:** a response can be empty (no data) when the device hasn't got one yet. The host then reads the response again, without sending the command again: the device keeps the command until it has given a real answer. The tools try 10 times, starting with a 2 ms wait and doubling it each time, so about 2 s in all. On nRF any command can answer late, because commands are handled in the main loop, not in the USB callback. On every platform, a successful `WRITE_COMMIT` answers only after the new config has been through `set_mapping_from_config()` and the first `process_mapping()`, and so does a `PERSIST` that arrives before that.
- `WRITE_CHUNK` offsets must be sequential, which is what lets the firmware program flash as the data arrives (see below).

## Custom descriptor

`Config.our_descriptor_number` 6 ("Custom") makes HID Remapper present `Config.custom_descriptor` as its report descriptor, optionally with `custom_vendor_id`/`custom_product_id`. Like any change of the emulated device type, it takes effect at the next boot; until then, reports aren't sent if the config asks for a different descriptor than the one the host enumerated.

User-defined descriptors go through `validate_custom_descriptor()` before anything else parses them, because the descriptor parser and the code that uses its output trust their input more than they should: at most 1024 bytes, no long items, Report Size ≤ 32 bits, Report Count ≤ 1024, usage ranges ≤ 4096 usages, report IDs 1–255 and either on all reports or none, at least one input report, and every input report at most 64 bytes including the report ID. A commit selecting an invalid descriptor fails with DECODE_ERROR; a custom descriptor that isn't selected is stored without checking. Output and feature reports from the host go to the connected devices' output usages, like the keyboard LEDs.

Since the VID:PID can change, tools find the config interface by its usage page (0xFF00, usage 0x20), not by VID:PID.

## Storage (RP2040/RP2350)

### Flash layout

The place in flash where firmware before the protobuf config kept its config (the "legacy config") is never written. If a user goes back to such firmware, it finds the config as it was before they upgraded. Changes made since then are lost.

Two 16 KB slots sit at fixed offsets just below the 1 MB mark, not relative to the end of flash. The end of flash comes from `PICO_FLASH_SIZE_BYTES`, which is fixed at build time and can be wrong when a generic build runs on a board we don't know. The generic `pico` build assumes 2 MB, so on a 1 MB board an end-relative address would point past the end of the chip. 1 MB is therefore the minimum flash size.

| region | offset from start of flash |
|---|---|
| firmware image | from 0 |
| slot A | 960 KB … 976 KB |
| slot B | 976 KB … 992 KB |
| hardware config (two 4 KB sectors, A/B) | 992 KB … 1000 KB |
| (free) | 1000 KB … 1 MB |

Other things are at the end of flash: the BT flash bank (end − 12 KB … end − 4 KB), the legacy config (the last sector on RP2040, the one before it on RP2350) and the sector that the RP2350-E10 workaround wipes. On a 1 MB board they overlap only the free area above 1000 KB.

At boot, the firmware compares `__flash_binary_end` with the start of slot A. If the image ever grows into the slots, the firmware refuses to write them and logs an error, rather than overwriting its own code.

Each 16 KB slot is laid out like this:

```
page 0 (256 bytes): header
    u32 magic      'HRC1'
    u32 sequence
    u32 length     of the encoded Config
    u32 crc32      of the encoded Config
    u32 header_crc32
page 1 onwards: encoded Config, max 16384 - 256 bytes
```

A slot is valid only if its header page has been programmed and both CRCs match. A slot whose header page is erased (all 0xFF) is invalid.

### No config buffer in RAM

Flash itself is the staging buffer, and the running config always lives in one of the two slots:

- **Write:** `WRITE_BEGIN` picks the slot that doesn't hold the persisted config. Call it the target slot. `WRITE_CHUNK` data collects in a 256-byte page buffer and is programmed into the target slot one page at a time, starting at page 1. Each 4 KB sector is erased the first time the data reaches it. The header page stays erased, so the target slot is invalid during the whole transfer.
- **Commit:** `WRITE_COMMIT` computes the CRC by reading the data back from the memory-mapped flash, then decodes it with nanopb directly from there, twice: first to check that it's valid and fits, which leaves the current config as it is, then to replace that config. It makes the target slot the running slot. The main loop then calls `set_mapping_from_config()`, and once that and the first `process_mapping()` have run with the new config, the firmware answers the command. Then:
  - **with the persist flag:** before answering, program the header page with `sequence = persisted sequence + 1`. The target slot becomes the persisted slot as well, and the one it replaced becomes the next write's target.
  - **without it:** leave the header page erased. The running config lives in an unpersisted slot, and the next boot ignores it and loads the persisted one.
- **No room for the tables made from it:** `WRITE_COMMIT` answers `CONFIG_TOO_BIG`, the new config isn't kept and the persisted one is loaded again, also when an unpersisted one was running before.
- **A crash** before the answer leaves the new config's header unprogrammed, so after a restart the previous config loads.
- **`PERSIST`:** programs the header of the running slot, if that slot isn't persisted yet. The header page is erased, so it's a single page program with no erase and no retransfer.
- **Read:** `READ_BEGIN(0)` returns the length and CRC of the running slot, and `READ_CHUNK` reads straight from flash. So tools get back exactly what was written, including what the firmware skips when it decodes the config (comments in expressions).

Nothing else is needed to keep an applied-but-not-persisted config from loading at boot: its header never gets written.

**One catch:** after an unpersisted apply, the only slot a new write can use is the running one, because the other slot is the persisted config and must survive. If a later commit then fails, the running config's bytes are gone, so the device reloads the persisted config. That only happens on a failed commit right after an unpersisted apply.

### Boot

1. Load the valid slot with the higher sequence number, using wraparound comparison.
2. If neither slot is valid but the legacy config is, import it, encode it, and write it to slot A with sequence 1.
3. If there's nothing at all, use defaults. An empty `Config` message means all defaults, so nothing needs to be written. `READ_BEGIN` returns length 0 in this case.

### Flash access

- Erase and program run with interrupts disabled, except in the builds that run from RAM. A sector erase takes tens of milliseconds, so a transfer stalls input handling once per 4 KB, and a persisted commit adds one page program. This happens in the main loop, in the feature report callbacks.
- The SDK's `flash_range_erase` and `flash_range_program` flush the XIP cache, so reading back right after programming is safe.

### Hardware config

`HardwareConfig` holds the pin overrides. It's stored apart from `Config`, so a shared or loaded config never carries one board's pins to another board, and resetting or loading a config doesn't touch it. It's implemented in `firmware/src/hardware_config.cc`, only in the single variant. In the web config tool it's on the Hardware tab, read with "Load from device" and written with "Save to device", before the config and only if it was changed.

- **What can be overridden:** the PIO-USB host ports' D+ pins (D− is always D+ + 1; up to `DeviceInfo.max_usb_host_ports`, which is `PIO_USB_ROOT_PORT_CNT`), the VBUS enable pin and its polarity, and the activity LED pin and inversion. A message with any of the other fields (UART, I2C, WS2812) is rejected with `INVALID` rather than silently ignored.
- **Storage:** two 4 KB sectors at 992 KB and 996 KB, used A/B, with the same slot code and layout as the config (header page, then data) and magic `'HRH1'`. A commit is one sector erase and two page programs.
- **Writing:** the commit always persists, whatever the flag says. The new pins only take effect after a restart, because PIO-USB and the LED are set up at boot, so there's a `REBOOT` command. `DeviceInfo.hardware_effective` shows the pins in use, `hardware_defaults` the build's own.
- **Only differences are stored:** the web config tool writes only the fields that differ from the build defaults, so the others keep following the build.
- **Validation on commit:** pins must be below 30 (and fit the 32-bit GPIO masks), no pin may be used twice (each port's D− counts), there must be 1 to `max_usb_host_ports` ports, and none may be a debug UART pin. Overrides must name the running build in `board`. Anything else is rejected with `INVALID`.
- **At boot:** overrides are loaded before anything uses the pins (the GPIO mask, `board_init()`, PIO-USB). Overrides whose `board` doesn't match the running build, or that don't validate, are ignored but not erased, so flashing the original build back restores them. Pins the overrides free up become available for GPIO mappings.
- **Reset:** writing an empty `HardwareConfig` (length 0) removes all overrides.
- **Recovery:** bad pins can't lock the user out. The config interface is on the native USB port, which no override touches, and BOOTSEL always works. The Hardware tab says so.

## Bluetooth build (nRF, Zephyr)

The same code as on RP2040/RP2350: the A/B slots of `config_storage.cc`, with platform hooks in `firmware-bluetooth/src/storage_nrf.cc` that use Zephyr's flash API. Flash (RRAM on the nRF54L) is memory mapped, so the slots are read in place and there's no config buffer in RAM here either.

- **Where:** a 32 KB `remapper_config_partition` in each board's overlay, for the two 16 KB slots. On the nRF52840 boards it's taken from the end of the application partition (0xe4000 … 0xec000, just below the settings partition), on the nRF54LM20 DK from the end of the second image partition, which only MCUboot would use. The settings partition (bonds, and the legacy config) isn't touched.
- **Legacy config:** it's read from settings (`remapper/config`) at boot, but only to import it when neither slot has a config. It's never written.
- **Flash writes** happen in the main loop, where the config commands are handled. With the SoftDevice Controller running, Zephyr's flash driver fits them in between radio activity (`SOC_FLASH_NRF_RADIO_SYNC_MPSL`).
- **Stack:** the main thread's stack is 2 KB, and decoding a config takes most of it, so `main()` keeps its own frame small (see the comments there).
- **nanopb:** the build uses the nanopb that comes with the nRF Connect SDK. The generator in `firmware/nanopb` doesn't work with the Python protobuf module in the Zephyr CI image.
- **Not here:** `HardwareConfig` (pin overrides) and GPIO.

## Monitor reports

While the monitor is enabled, the device sends input reports with ID 101 on the config interface. The 63 bytes after the report ID are a sequence of items, followed by zeros if there's room left. Each item is a header byte and then, in this order:

| field | present if |
| --- | --- |
| port path | header bit 2 |
| usage page of the top-level collection | header bit 4 |
| usage ID of the top-level collection | header bit 4 |
| usage page | header bit 3 |
| usage ID | always |
| value | header bits 0-1 are 3 |

All of them are varints like in protobuf (7 bits per byte, least significant first, high bit set if more follow). The value is zigzag encoded, like protobuf's `sint32`.

| header bits 0-1 | meaning |
| --- | --- |
| 0 | no more items in this report |
| 1 | the value is 0 |
| 2 | the value is 1 |
| 3 | the value follows |

Bits 5-7 of the header are 0.

A port path, top-level collection or usage page that's not present is the same as the previous item's. Each report starts with all of them at 0, so a lost report doesn't affect the ones that come after it. A top-level collection of 0 means it's not known. The port path is as in `Mapping.source_port`, 0 for inputs that don't come from a device.

## Log reports

The device sends messages for the user to see as input reports with ID 102 on the config interface, without being asked to. The first byte after the report ID is the message type (0 = general, others may be added), the other 62 are the text in UTF-8, followed by zeros if it's shorter. Messages that don't fit are cut off. Messages sent when nothing is listening are usually lost (a few can arrive when something starts to).

## Locked configuration

With `Config.lock_configuration` set, the device starts without the configuration interface: the USB configuration has only the emulated device's interface, and requests to interface 1 are ignored. It takes effect at the next restart. A mapping to "unlock config" (`0xFFFA0001`, in our top-level collection) brings the interface back: when it's triggered and the interface isn't there, the device sets a flag that survives a reboot (a watchdog scratch register on RP2040/RP2350, GPREGRET2 on nRF) and reboots. The flag is cleared at boot, so the interface is only there until the next restart.

Without such a mapping, `firmware/make_wipe_config.py` makes `wipe_config.uf2`, which resets the config to the defaults without touching the firmware. It has a part for RP2040, RP2350 and nRF52840 boards each, and every bootloader only writes its own. They write an empty config to slot A and erase slot B's header. Erasing both slots wouldn't do, because then the firmware imports the legacy config, if there is one. The pin overrides and Bluetooth bonds stay.

## Actions

Targets on page `0xFFFA`, in our top-level collection, make HID Remapper do something when a mapping to them is triggered: `1` unlocks the configuration (see above), `2` resets HID Remapper. Resetting needs what triggers it to have been released at some point since HID Remapper started, so that holding it doesn't reset it over and over.
