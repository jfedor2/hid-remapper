#include "config_storage.h"

#include <cstddef>
#include <cstring>

#include "crc.h"

SlotPair::SlotPair(uint32_t slot_a_offset, uint32_t slot_b_offset, uint32_t slot_size, uint32_t magic)
    : slot_offset{ slot_a_offset, slot_b_offset }, slot_size(slot_size), magic(magic) {
}

bool SlotPair::read_header(int slot, header_t* header) const {
    const uint8_t* ptr = storage_read_ptr(slot_offset[slot]);
    memcpy(header, ptr, sizeof(header_t));
    return (header->magic == magic) &&
           (header->header_crc32 == crc32((const uint8_t*) header, offsetof(header_t, header_crc32))) &&
           (header->length <= max_length()) &&
           (header->crc32 == crc32(ptr + STORAGE_PAGE_SIZE, header->length));
}

void SlotPair::init() {
    uint32_t lo = slot_offset[0] < slot_offset[1] ? slot_offset[0] : slot_offset[1];
    uint32_t hi = slot_offset[0] < slot_offset[1] ? slot_offset[1] : slot_offset[0];
    writable = storage_area_writable(lo, hi + slot_size - lo);

    persisted_slot = -1;
    header_t headers[2];
    bool valid[2];
    for (int i = 0; i < 2; i++) {
        valid[i] = read_header(i, &headers[i]);
    }
    if (valid[0] && valid[1]) {
        // wraparound comparison
        persisted_slot = ((int32_t) (headers[1].sequence - headers[0].sequence) > 0) ? 1 : 0;
    } else if (valid[0]) {
        persisted_slot = 0;
    } else if (valid[1]) {
        persisted_slot = 1;
    }

    running_slot = persisted_slot;
    if (persisted_slot >= 0) {
        persisted_sequence = headers[persisted_slot].sequence;
        running_len = headers[persisted_slot].length;
        running_crc32 = headers[persisted_slot].crc32;
    } else {
        persisted_sequence = 0;
        running_len = 0;
        running_crc32 = 0;
    }
    target_slot = -1;
}

const uint8_t* SlotPair::running_data() const {
    if (running_slot < 0) {
        return nullptr;
    }
    return storage_read_ptr(slot_offset[running_slot] + STORAGE_PAGE_SIZE);
}

uint32_t SlotPair::running_length() const {
    return running_slot >= 0 ? running_len : 0;
}

uint32_t SlotPair::running_crc() const {
    return running_slot >= 0 ? running_crc32 : 0;
}

const uint8_t* SlotPair::written_data() const {
    if (target_slot < 0) {
        return nullptr;
    }
    return storage_read_ptr(slot_offset[target_slot] + STORAGE_PAGE_SIZE);
}

StorageResult SlotPair::write_begin(uint32_t length) {
    if (!writable) {
        return StorageResult::NOT_WRITABLE;
    }
    if (length > max_length()) {
        return StorageResult::TOO_BIG;
    }

    if ((running_slot >= 0) && (running_slot != persisted_slot)) {
        // The running config isn't persisted, so the persisted one is in the
        // other slot and has to survive. The only slot we can use is the
        // running one.
        target_slot = running_slot;
    } else if (persisted_slot >= 0) {
        target_slot = 1 - persisted_slot;
    } else {
        target_slot = 0;
    }
    target_was_running = (target_slot == running_slot);
    write_verified = false;
    write_length = length;
    write_pos = 0;
    erased_end = 0;
    memset(page_buf, 0xFF, sizeof(page_buf));

    return StorageResult::OK;
}

void SlotPair::ensure_erased(uint32_t offset_in_slot) {
    while (erased_end <= offset_in_slot) {
        storage_erase_sector(slot_offset[target_slot] + erased_end);
        erased_end += STORAGE_SECTOR_SIZE;
    }
}

void SlotPair::flush_page() {
    uint32_t page = (write_pos - 1) / STORAGE_PAGE_SIZE;
    uint32_t offset_in_slot = STORAGE_PAGE_SIZE + page * STORAGE_PAGE_SIZE;
    ensure_erased(offset_in_slot);
    storage_program_page(slot_offset[target_slot] + offset_in_slot, page_buf);
    memset(page_buf, 0xFF, sizeof(page_buf));
}

StorageResult SlotPair::write_chunk(uint32_t offset, const uint8_t* data, uint32_t len) {
    if ((target_slot < 0) || write_verified || (offset != write_pos) || (len > write_length - write_pos)) {
        return StorageResult::BAD_OFFSET;
    }

    for (uint32_t i = 0; i < len; i++) {
        page_buf[write_pos % STORAGE_PAGE_SIZE] = data[i];
        write_pos++;
        if (write_pos % STORAGE_PAGE_SIZE == 0) {
            flush_page();
        }
    }

    return StorageResult::OK;
}

StorageResult SlotPair::write_finish(uint32_t crc) {
    if ((target_slot < 0) || write_verified || (write_pos != write_length)) {
        return StorageResult::BAD_OFFSET;
    }

    if (write_pos % STORAGE_PAGE_SIZE != 0) {
        flush_page();
    }
    // The header page has to be erased even if there was no data.
    ensure_erased(0);

    if (crc32(written_data(), write_length) != crc) {
        return StorageResult::CRC_MISMATCH;
    }

    write_crc32 = crc;
    write_verified = true;

    return StorageResult::OK;
}

void SlotPair::program_header(int slot, uint32_t length, uint32_t crc) {
    uint32_t sequence = (persisted_slot >= 0) ? persisted_sequence + 1 : 1;

    header_t header = {
        .magic = magic,
        .sequence = sequence,
        .length = length,
        .crc32 = crc,
    };
    header.header_crc32 = crc32((const uint8_t*) &header, offsetof(header_t, header_crc32));

    uint8_t buf[STORAGE_PAGE_SIZE];
    memset(buf, 0xFF, sizeof(buf));
    memcpy(buf, &header, sizeof(header));
    storage_program_page(slot_offset[slot], buf);

    persisted_slot = slot;
    persisted_sequence = sequence;
}

StorageResult SlotPair::commit(bool persist) {
    if ((target_slot < 0) || !write_verified) {
        return StorageResult::BAD_OFFSET;
    }

    if (persist) {
        program_header(target_slot, write_length, write_crc32);
    }

    running_slot = target_slot;
    running_len = write_length;
    running_crc32 = write_crc32;
    target_slot = -1;

    return StorageResult::OK;
}

bool SlotPair::abort() {
    if (target_slot < 0) {
        return false;
    }

    bool lost = target_was_running && (erased_end > 0);
    target_slot = -1;

    if (lost) {
        run_persisted();
    }

    return lost;
}

void SlotPair::run_persisted() {
    target_slot = -1;
    running_slot = persisted_slot;
    header_t header;
    if ((persisted_slot >= 0) && read_header(persisted_slot, &header)) {
        running_len = header.length;
        running_crc32 = header.crc32;
    } else {
        running_slot = -1;
    }
}

StorageResult SlotPair::persist_running() {
    if (!writable) {
        return StorageResult::NOT_WRITABLE;
    }
    if (running_slot < 0) {
        return StorageResult::NOTHING_TO_PERSIST;
    }
    if (running_slot == persisted_slot) {
        return StorageResult::OK;
    }
    if (target_slot == running_slot) {
        // being overwritten by a write in progress
        return StorageResult::BAD_OFFSET;
    }

    program_header(running_slot, running_len, running_crc32);

    return StorageResult::OK;
}
