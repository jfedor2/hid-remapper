#ifndef _CONFIG_STORAGE_H_
#define _CONFIG_STORAGE_H_

#include <stdint.h>

// A/B pair of flash slots holding one blob.
//
// Each slot is a 256-byte header page followed by the data. A slot is valid
// only once its header page is programmed and both CRCs match, so a slot
// being written, or written but not persisted, is ignored at boot.
//
// The slots double as the staging buffer for incoming data: chunks are
// programmed into the target slot as they arrive, a page at a time.

// Platform hooks. Offsets are from the start of flash.
#define STORAGE_SECTOR_SIZE 4096
#define STORAGE_PAGE_SIZE 256
void storage_erase_sector(uint32_t offset);
void storage_program_page(uint32_t offset, const uint8_t* data);
const uint8_t* storage_read_ptr(uint32_t offset);
bool storage_area_writable(uint32_t offset, uint32_t size);  // not overlapping our own image

enum class StorageResult : uint8_t {
    OK = 0,
    TOO_BIG,
    BAD_OFFSET,
    CRC_MISMATCH,
    NOT_WRITABLE,
    NOTHING_TO_PERSIST,
};

class SlotPair {
public:
    SlotPair(uint32_t slot_a_offset, uint32_t slot_b_offset, uint32_t slot_size, uint32_t magic);

    // Scans both slots. The valid one with the newer sequence number becomes
    // both the persisted and the running slot.
    void init();

    uint32_t max_length() const { return slot_size - STORAGE_PAGE_SIZE; }

    // The bytes of the running config. Length 0 if there is none.
    const uint8_t* running_data() const;
    uint32_t running_length() const;
    uint32_t running_crc() const;
    bool has_persisted() const { return persisted_slot >= 0; }

    // Writing. Chunks must arrive in order. finish() checks the length and the
    // CRC of what's in flash. commit() makes the written slot the running one
    // and, with persist, also the persisted one.
    StorageResult write_begin(uint32_t length);
    StorageResult write_chunk(uint32_t offset, const uint8_t* data, uint32_t len);
    StorageResult write_finish(uint32_t crc);
    const uint8_t* written_data() const;
    uint32_t written_length() const { return write_length; }
    StorageResult commit(bool persist);
    // Returns true if the running config's bytes were overwritten by this
    // write (only possible after an unpersisted commit) and the caller has to
    // reload the persisted config.
    bool abort();
    // Makes the persisted slot the running one again (no running config if
    // there is none). The caller has to reload it.
    void run_persisted();

    // Programs the header of the running slot if it isn't persisted yet.
    StorageResult persist_running();

private:
    struct header_t {
        uint32_t magic;
        uint32_t sequence;
        uint32_t length;
        uint32_t crc32;
        uint32_t header_crc32;
    };

    bool read_header(int slot, header_t* header) const;
    void ensure_erased(uint32_t offset_in_slot);
    void flush_page();
    void program_header(int slot, uint32_t length, uint32_t crc);

    const uint32_t slot_offset[2];
    const uint32_t slot_size;
    const uint32_t magic;
    bool writable = false;

    int persisted_slot = -1;
    uint32_t persisted_sequence = 0;
    int running_slot = -1;
    uint32_t running_len = 0;
    uint32_t running_crc32 = 0;

    int target_slot = -1;
    bool target_was_running = false;
    bool write_verified = false;
    uint32_t write_length = 0;
    uint32_t write_pos = 0;
    uint32_t write_crc32 = 0;
    uint32_t erased_end = 0;  // offset in slot up to which the target slot is erased
    uint8_t page_buf[STORAGE_PAGE_SIZE];
};

#endif
