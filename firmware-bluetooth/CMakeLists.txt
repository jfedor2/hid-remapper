cmake_minimum_required(VERSION 3.20.0)

add_compile_definitions(PERSISTED_CONFIG_SIZE=2048)

list(APPEND EXTRA_DTC_OVERLAY_FILE ${CMAKE_CURRENT_LIST_DIR}/hid_dev.overlay)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(NONE)

set(REMAPPER_SRC ../firmware/src)

# Config protobuf (../proto/config.proto), encoded and decoded with nanopb,
# generated the same way as in the RP2040 build, but with the nanopb that
# comes with the SDK: the generator in ../firmware/nanopb doesn't work with
# the Python protobuf module in the Zephyr CI image.
set(NANOPB_PATH "${ZEPHYR_NANOPB_MODULE_DIR}")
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
add_dependencies(app config_proto_gen)

# Build ID (DeviceInfo.build_id), as in ../firmware/CMakeLists.txt.
set(GIT_DESCRIBE_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_target(git_describe
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_CURRENT_LIST_DIR}/..
        -DOUTPUT=${GIT_DESCRIBE_DIR}/git_describe.h
        -P ${CMAKE_CURRENT_LIST_DIR}/../firmware/git_describe.cmake
    BYPRODUCTS ${GIT_DESCRIBE_DIR}/git_describe.h
)
add_dependencies(app git_describe)

target_compile_definitions(app PRIVATE
    REMAPPER_VARIANT=hid_remapper_Variant_VARIANT_BLUETOOTH
    REMAPPER_BOARD="${BOARD}"
    # Bluetooth builds connect fewer devices, and have less RAM to spare.
    DEVICE_INPUTS_MAX=512
    # What's left over for rebuilding the tables when devices connect, see scratch.cc.
    SCRATCH_BYTES=12288
)

# -DMEMORY_CHECKS=ON: report anything allocated once the main loop runs (malloc_guard.cc).
option(MEMORY_CHECKS "Report allocations after boot" OFF)
if(MEMORY_CHECKS)
    target_compile_definitions(app PRIVATE MEMORY_CHECKS)
    zephyr_ld_options(-Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=aligned_alloc)
endif()

target_include_directories(app PRIVATE ${REMAPPER_SRC} ${CONFIG_PROTO_GEN_DIR} ${NANOPB_PATH} ${GIT_DESCRIBE_DIR})

target_sources(app PRIVATE
    src/main.cc
    src/storage_nrf.cc
    ${REMAPPER_SRC}/config.cc
    ${REMAPPER_SRC}/config_pb.cc
    ${REMAPPER_SRC}/config_store.cc
    ${REMAPPER_SRC}/config_pb_cmds.cc
    ${REMAPPER_SRC}/config_storage.cc
    ${REMAPPER_SRC}/crc.cc
    ${REMAPPER_SRC}/descriptor_parser.cc
    ${REMAPPER_SRC}/globals.cc
    ${REMAPPER_SRC}/interval_override.cc
    ${REMAPPER_SRC}/our_descriptor.cc
    ${REMAPPER_SRC}/quirks.cc
    ${REMAPPER_SRC}/remapper.cc
    ${REMAPPER_SRC}/scratch.cc
    ${REMAPPER_SRC}/malloc_guard.cc
    ${REMAPPER_SRC}/message_log.cc
    ${REMAPPER_SRC}/ps_auth.cc
    ${CONFIG_PROTO_GEN_DIR}/config.pb.c
    ${NANOPB_PATH}/pb_common.c
    ${NANOPB_PATH}/pb_decode.c
    ${NANOPB_PATH}/pb_encode.c
)
