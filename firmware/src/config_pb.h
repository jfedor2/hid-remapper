#ifndef _CONFIG_PB_H_
#define _CONFIG_PB_H_

#include <stdint.h>

#include "config_storage.h"
#include "types.h"

// Protobuf config (proto/config.proto) stored in A/B flash slots.

// Loads the config at boot. If neither slot has one, imports the legacy
// config (if valid) and writes it to a slot. The legacy location itself is
// never written.
void config_pb_init(const uint8_t* legacy_config);

// Encodes the current config into the next slot and persists it.
PersistConfigReturnCode persist_config_pb();

// Decodes a config and, if it's valid, makes it the current one. Settings
// absent from the message get their defaults. Returns false (leaving the
// current config untouched) if it doesn't decode or doesn't validate.
bool apply_config_pb(const uint8_t* data, uint32_t len, bool at_boot);

SlotPair& config_slots();

#endif
