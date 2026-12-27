#ifndef _CONFIG_PB_H_
#define _CONFIG_PB_H_

#include <stdint.h>

#include "config_storage.h"
#include "types.h"

// Protobuf config (proto/config.proto) stored in A/B flash slots.

// Loads the config at boot. If neither slot has one, imports the legacy
// config (if there is one and it's valid) and writes it to a slot. The
// legacy location itself is never written.
void config_pb_init(const uint8_t* legacy_config);

// Encodes the current config into the next slot and persists it.
PersistConfigReturnCode persist_config_pb();

// Config.config_version this firmware writes, and the highest one it loads.
#define CONFIG_PB_VERSION 19

enum class ApplyConfigResult : uint8_t {
    OK,
    INVALID,        // doesn't decode or doesn't validate
    NEWER_VERSION,  // config_version is higher than CONFIG_PB_VERSION
    TOO_BIG,        // over CONFIG_UNITS or another limit
};

// Decodes a config and, if it's valid, makes it the current one. Settings
// absent from the message get their defaults. Anything but OK leaves the
// current config untouched.
ApplyConfigResult apply_config_pb(const uint8_t* data, uint32_t len, bool at_boot);

SlotPair& config_slots();

// Config interface commands with the protobuf framing (version byte 19, 63-byte
// report, CRC at the end).
#define CONFIG_PB_FRAMING_VERSION 19

// Handles a blob transfer command. Returns false if it isn't one.
bool config_pb_handle_command(ConfigCommand command, const uint8_t* data);
// The commands that do something rather than transfer a blob.
bool config_pb_is_action_command(ConfigCommand command);
// Response to the last command, as a whole report. 0 if there is none.
uint16_t config_pb_fill_response(ConfigCommand command, uint8_t* buffer, uint16_t reqlen);
// The main loop calls these after set_mapping_from_config() and after
// process_mapping(). A config the host wrote is only persisted (and the
// command answered) once both have run with it, so that one that crashes us
// there never makes it to flash. fits is what set_mapping_from_config()
// returned: a config that didn't fit isn't kept, the persisted one is loaded
// again and the command fails.
void config_pb_mappings_set(bool fits);
// Returns true if that answered a command (the response is ready now).
bool config_pb_mapping_processed();

#endif
