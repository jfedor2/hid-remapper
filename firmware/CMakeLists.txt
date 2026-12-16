cmake_minimum_required(VERSION 3.13)

add_compile_definitions(PICO_DEFAULT_UART_BAUD_RATE=921600)
add_compile_definitions(PERSISTED_CONFIG_SIZE=4096)
add_compile_definitions(PICO_XOSC_STARTUP_DELAY_MULTIPLIER=64)

set(PICO_SDK_PATH "${CMAKE_CURRENT_LIST_DIR}/pico-sdk")
set(PICO_TINYUSB_PATH "${CMAKE_CURRENT_LIST_DIR}/tinyusb")
set(PICO_PIO_USB_PATH "${CMAKE_CURRENT_LIST_DIR}/Pico-PIO-USB")
set(PICO_BOARD_HEADER_DIRS "${CMAKE_CURRENT_LIST_DIR}/src/boards")

include(pico_sdk_import.cmake)

# RP2040 runs at 192 MHz: a multiple of 48 MHz for Pico-PIO-USB, within the
# chip's 200 MHz rating with the core at 1.15 V. The flash clock divider goes
# up to 4 (48 MHz) so that flash chips on all sorts of boards keep up. Set
# before pico_sdk_init() so that the SDK's boot2 gets the divider too.
if(PICO_PLATFORM STREQUAL "rp2040")
    add_compile_definitions(
        SYS_CLK_HZ=192000000
        PLL_SYS_VCO_FREQ_HZ=1536000000
        PLL_SYS_POSTDIV1=4
        PLL_SYS_POSTDIV2=2
        SYS_CLK_VREG_VOLTAGE_AUTO_ADJUST=1
        SYS_CLK_VREG_VOLTAGE_MIN=VREG_VOLTAGE_1_15
        PICO_FLASH_SPI_CLKDIV=4
    )
endif()

project(remapper)

pico_sdk_init()

# Panic and HardFault handlers that blink a pattern on PICO_DEFAULT_LED_PIN
# (see src/fault_led.cc).
function(add_fault_led TARGET)
    target_sources(${TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src/fault_led.cc)
    target_compile_definitions(${TARGET} PRIVATE PICO_PANIC_FUNCTION=fault_led_panic)
endfunction()

check_and_add_pico_pio_usb_support()

# Config protobuf (../proto/config.proto), encoded and decoded with nanopb.
# The generator runs protoc with nanopb's plugin, which needs the Python
# protobuf module.
set(NANOPB_PATH "${CMAKE_CURRENT_LIST_DIR}/nanopb")
set(CONFIG_PROTO_DIR "${CMAKE_CURRENT_LIST_DIR}/../proto")
set(CONFIG_PROTO_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/proto_gen")
find_program(PROTOC protoc REQUIRED)
add_custom_command(
    OUTPUT ${CONFIG_PROTO_GEN_DIR}/config.pb.c ${CONFIG_PROTO_GEN_DIR}/config.pb.h
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CONFIG_PROTO_GEN_DIR}
    COMMAND ${PROTOC}
        --experimental_allow_proto3_optional
        --plugin=protoc-gen-nanopb=${NANOPB_PATH}/generator/protoc-gen-nanopb
        -I${CONFIG_PROTO_DIR}
        --nanopb_opt=-f${CONFIG_PROTO_DIR}/config.options
        --nanopb_out=${CONFIG_PROTO_GEN_DIR}
        ${CONFIG_PROTO_DIR}/config.proto
    DEPENDS ${CONFIG_PROTO_DIR}/config.proto ${CONFIG_PROTO_DIR}/config.options
    COMMENT "Generating config.pb.c/h with nanopb"
)
add_custom_target(config_proto_gen DEPENDS ${CONFIG_PROTO_GEN_DIR}/config.pb.c ${CONFIG_PROTO_GEN_DIR}/config.pb.h)

# Build ID (DeviceInfo.build_id): the git tag, or the commit hash plus "-dirty".
# Regenerated on every build.
set(GIT_DESCRIBE_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_target(git_describe
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_CURRENT_LIST_DIR}/..
        -DOUTPUT=${GIT_DESCRIBE_DIR}/git_describe.h
        -P ${CMAKE_CURRENT_LIST_DIR}/git_describe.cmake
    BYPRODUCTS ${GIT_DESCRIBE_DIR}/git_describe.h
)

# cmake -DMEMORY_CHECKS=ON: report anything allocated once the main loop runs (malloc_guard.cc).
option(MEMORY_CHECKS "Report allocations after boot" OFF)
function(add_memory_checks TARGET)
    if(MEMORY_CHECKS)
        target_compile_definitions(${TARGET} PRIVATE MEMORY_CHECKS)
        target_link_options(${TARGET} PRIVATE
            -Wl,--wrap=_malloc_r -Wl,--wrap=_calloc_r -Wl,--wrap=_realloc_r -Wl,--wrap=_memalign_r)
    endif()
endfunction()

function(add_config_proto TARGET VARIANT)
    target_compile_definitions(${TARGET} PRIVATE
        REMAPPER_VARIANT=hid_remapper_Variant_VARIANT_${VARIANT}
        REMAPPER_BOARD="${PICO_BOARD}"
    )
    target_sources(${TARGET} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/src/config_pb.cc
        ${CMAKE_CURRENT_LIST_DIR}/src/config_store.cc
        ${CMAKE_CURRENT_LIST_DIR}/src/config_pb_cmds.cc
        ${CMAKE_CURRENT_LIST_DIR}/src/config_storage.cc
        ${CMAKE_CURRENT_LIST_DIR}/src/storage_rp.cc
        ${CONFIG_PROTO_GEN_DIR}/config.pb.c
        ${NANOPB_PATH}/pb_common.c
        ${NANOPB_PATH}/pb_decode.c
        ${NANOPB_PATH}/pb_encode.c
    )
    target_include_directories(${TARGET} PRIVATE ${CONFIG_PROTO_GEN_DIR} ${NANOPB_PATH} ${GIT_DESCRIBE_DIR})
    target_link_libraries(${TARGET} hardware_watchdog)
    add_dependencies(${TARGET} config_proto_gen git_describe)
endfunction()

# Pin overrides (HardwareConfig), only in the single variant.
function(add_hardware_config TARGET)
    target_compile_definitions(${TARGET} PRIVATE HW_PIN_OVERRIDES=1)
    target_sources(${TARGET} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src/hardware_config.cc)
endfunction()

add_compile_options(-Wall)

add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-std=c++17>)

if((PICO_BOARD STREQUAL "pico") OR (PICO_BOARD STREQUAL "pico2"))
add_compile_definitions(GPIO_VALID_PINS_BASE=0b00011100011111111111111111111111)
endif()


add_executable(remapper
    src/main.cc
    src/our_gpio.cc
    src/remapper.cc
    src/scratch.cc
    src/malloc_guard.cc
    src/message_log.cc
    src/remapper_single.cc
    src/crc.cc
    src/descriptor_parser.cc
    src/tinyusb_stuff.cc
    src/usb_config_descriptor.cc
    src/our_descriptor.cc
    src/globals.cc
    src/config.cc
    src/quirks.cc
    src/interval_override.cc
    src/out_report.cc
    src/tick.cc
    src/activity_led.cc
    src/ps_auth.cc
    src/app_driver.cc
    src/xbox.cc
)

if((PICO_BOARD STREQUAL "pico") OR (PICO_BOARD STREQUAL "pico2"))
target_compile_definitions(remapper PUBLIC PICO_DEFAULT_UART_TX_PIN=16)
target_compile_definitions(remapper PUBLIC PICO_DEFAULT_UART_RX_PIN=17)
target_compile_definitions(remapper PUBLIC PICO_DEFAULT_PIO_USB_DP_PIN=0)
target_compile_definitions(remapper PUBLIC PICO_DEFAULT_PIO_USB_DP_PIN2=2)
# target_compile_definitions(remapper PUBLIC PICO_DEFAULT_PIO_USB_DP_PIN3=4)
# target_compile_definitions(remapper PUBLIC PICO_DEFAULT_PIO_USB_DP_PIN4=6)
# target_compile_definitions(remapper PUBLIC PIO_USB_ROOT_PORT_CNT=4)
endif()

target_include_directories(remapper PRIVATE
    src
    src/tusb_config_both
    ${PICO_PIO_USB_PATH}
)

target_link_libraries(remapper
    pico_stdlib
    pico_unique_id
    hardware_pio
    hardware_dma
    hardware_flash
    $<$<STREQUAL:${PICO_BOARD},remapper_v8>:hardware_adc>
    tinyusb_device
    tinyusb_host
    tinyusb_board
    tinyusb_pico_pio_usb
)

pico_set_binary_type(remapper copy_to_ram)
pico_add_linker_script_override_path(remapper ${CMAKE_CURRENT_LIST_DIR}/linker_single FILES section_copy_to_ram_rodata.incl)
add_fault_led(remapper)
add_memory_checks(remapper)
add_config_proto(remapper SINGLE)
add_hardware_config(remapper)
pico_add_extra_outputs(remapper)


add_executable(remapper_dual_a
    src/main.cc
    src/our_gpio.cc
    src/remapper.cc
    src/scratch.cc
    src/malloc_guard.cc
    src/message_log.cc
    src/remapper_dual_a.cc
    src/crc.cc
    src/descriptor_parser.cc
    src/tinyusb_stuff.cc
    src/usb_config_descriptor.cc
    src/our_descriptor.cc
    src/globals.cc
    src/config.cc
    src/quirks.cc
    src/interval_override.cc
    src/serial.cc
    src/tick.cc
    src/activity_led.cc
    src/ps_auth.cc
    $<$<STREQUAL:${PICO_BOARD},remapper_v7>:src/i2c.cc>
    $<$<STREQUAL:${PICO_BOARD},remapper_v7>:src/mcp4651.cc>
)
target_include_directories(remapper_dual_a PRIVATE
    src
    src/tusb_config_device
)
target_link_libraries(remapper_dual_a
    pico_stdlib
    hardware_flash
    $<$<STREQUAL:${PICO_BOARD},remapper_v7>:hardware_i2c>
    hardware_pio
    tinyusb_device
    tinyusb_board
    pico_unique_id
)
add_fault_led(remapper_dual_a)
add_memory_checks(remapper_dual_a)
add_config_proto(remapper_dual_a DUAL)
pico_add_extra_outputs(remapper_dual_a)

add_executable(remapper_dual_b
    src/remapper_dual_b.cc
    src/crc.cc
    src/interval_override.cc
    src/serial.cc
    src/out_report.cc
    src/activity_led.cc
    src/app_driver.cc
    src/xbox.cc
)
target_include_directories(remapper_dual_b PRIVATE
    src
    src/tusb_config_host
)
target_link_libraries(remapper_dual_b
    pico_stdlib
    tinyusb_host
    tinyusb_board
)
add_fault_led(remapper_dual_b)
pico_add_extra_outputs(remapper_dual_b)
pico_add_hex_output(remapper_dual_b)

add_custom_command(
  OUTPUT dual_b_binary.c dual_b_binary.h
  DEPENDS remapper_dual_b
  COMMAND srec_cat remapper_dual_b.hex -Intel -Output dual_b_binary.c -C-Array dual_b_binary -INClude
  VERBATIM
)

add_executable(remapper_serial
    src/main.cc
    src/our_gpio.cc
    src/remapper.cc
    src/scratch.cc
    src/malloc_guard.cc
    src/message_log.cc
    src/remapper_serial.cc
    src/crc.cc
    src/descriptor_parser.cc
    src/tinyusb_stuff.cc
    src/usb_config_descriptor.cc
    src/our_descriptor.cc
    src/globals.cc
    src/config.cc
    src/quirks.cc
    src/interval_override.cc
    src/tick.cc
    src/activity_led.cc
    src/ps_auth.cc
)
target_include_directories(remapper_serial PRIVATE
    src
    src/tusb_config_device
)
target_link_libraries(remapper_serial
    pico_stdlib
    pico_unique_id
    hardware_flash
    tinyusb_device
    tinyusb_board
)
add_fault_led(remapper_serial)
add_memory_checks(remapper_serial)
add_config_proto(remapper_serial SERIAL)
pico_add_extra_outputs(remapper_serial)

add_executable(flash_b_side
    src/flash_b_side.cc
    dual_b_binary.c
    src/pico_debug/swd.c
    src/pico_debug/flash.c
    src/pico_debug/adi.c
)
target_include_directories(flash_b_side PRIVATE
    src
    src/pico_debug
)
target_link_libraries(flash_b_side
    pico_stdlib
    hardware_pio
)
pico_generate_pio_header(flash_b_side ${CMAKE_CURRENT_LIST_DIR}/src/pico_debug/swd.pio)
pico_add_extra_outputs(flash_b_side)
pico_set_binary_type(flash_b_side no_flash)

add_custom_command(
    OUTPUT remapper_dual_combined.uf2
    DEPENDS remapper_dual_a flash_b_side
    COMMAND ${CMAKE_CURRENT_LIST_DIR}/combine_uf2.py remapper_dual_a.uf2 flash_b_side.uf2 remapper_dual_combined.uf2
    VERBATIM
)

add_custom_target(remapper_dual_combined ALL
    DEPENDS remapper_dual_combined.uf2
)

if(PICO_CYW43_SUPPORTED)

add_executable(remapper_bt
    src/main_bt.cc
    src/activity_led.cc
    src/our_gpio.cc
    src/main_bt_usb.cc
    src/remapper.cc
    src/scratch.cc
    src/malloc_guard.cc
    src/message_log.cc
    src/crc.cc
    src/descriptor_parser.cc
    src/tinyusb_stuff.cc
    src/usb_config_descriptor.cc
    src/our_descriptor.cc
    src/globals.cc
    src/config.cc
    src/quirks.cc
    src/interval_override.cc
    src/tick.cc
    src/ps_auth.cc
)
target_include_directories(remapper_bt PRIVATE
    src
    src/tusb_config_device
)
# Keep BTstack's link-key flash storage (2 sectors) clear of the remapper
# config sector. On RP2350 the config is one sector further down (the last
# sector gets wiped on every UF2 flash - see main_bt.cc / RP2350-E10), so the
# BTstack storage moves down to match.
if(PICO_PLATFORM STREQUAL "rp2040")
    set(remapper_bt_flash_bank_offset "PICO_FLASH_SIZE_BYTES-4096-8192")
else()
    set(remapper_bt_flash_bank_offset "PICO_FLASH_SIZE_BYTES-8192-8192")
endif()
target_compile_definitions(remapper_bt PRIVATE
    REMAPPER_BT
    # Bluetooth builds connect fewer devices, and have less RAM to spare.
    DEVICE_INPUTS_MAX=512
    PICO_FLASH_BANK_STORAGE_OFFSET=${remapper_bt_flash_bank_offset}
    # We use the CYW43 chip for Bluetooth only, no networking.
    CYW43_LWIP=0
    # The Pico W's own LED is on the CYW43 chip and too slow to drive (and
    # unusable in a fault handler), so the LEDs go on regular GPIOs. The
    # default LED is the activity LED, like in the USB versions, and also shows
    # the fault patterns (fault_led.cc).
    PICO_DEFAULT_LED_PIN=4
    STATUS_LED_PIN=3
    # Short press: pair a new device. Hold for more than 3 seconds: forget all
    # paired devices (and start pairing).
    PAIRING_BUTTON_PIN=2
)
target_link_libraries(remapper_bt
    pico_stdlib
    pico_unique_id
    hardware_flash
    hardware_watchdog
    tinyusb_device
    tinyusb_board
    pico_btstack_classic
    pico_btstack_cyw43
    pico_btstack_flash_bank
    pico_cyw43_arch_poll
)
# Running the CYW43 driver and BTstack from flash is too slow to keep up with a
# device that sends reports every millisecond or so.
pico_set_binary_type(remapper_bt copy_to_ram)
pico_add_linker_script_override_path(remapper_bt ${CMAKE_CURRENT_LIST_DIR}/linker_bt FILES section_copy_to_ram_rodata.incl)
add_fault_led(remapper_bt)
add_memory_checks(remapper_bt)
add_config_proto(remapper_bt BLUETOOTH)
pico_add_extra_outputs(remapper_bt)

endif()
