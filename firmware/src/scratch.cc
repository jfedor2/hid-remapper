#include <string.h>

#include "scratch.h"

// The scratch area grows down from its top, the kept block (if there is one) at the very
// top. Not thread safe, the scratch area is only used from the main loop.
//
// On the Pico variants it's the RAM between the heap and the stack: the heap grows up
// from the end of our static data, and once we're running nothing allocates any more,
// so the rest is ours. The SDK's _sbrk() is weak, ours doesn't let the heap grow into
// the scratch area. Elsewhere it's a static buffer of SCRATCH_BYTES.

#if PICO_ON_DEVICE
#include <malloc.h>

extern "C" char end;  // set by the linker
extern "C" char __StackLimit;

static char* heap_end = &end;
static uint8_t* const ram_top = (uint8_t*) &__StackLimit;
static uint8_t* floor() {
    return (uint8_t*) heap_end;
}
static void give_back_heap() {
    // Give back what's free at the top of the heap.
    malloc_trim(0);
}
#else
#ifndef SCRATCH_BYTES
#define SCRATCH_BYTES (1024 * 1024)
#endif
alignas(8) static uint8_t scratch_buffer[SCRATCH_BYTES];
static uint8_t* const ram_top = scratch_buffer + sizeof(scratch_buffer);
static uint8_t* floor() {
    return scratch_buffer;
}
static void give_back_heap() {
}
#endif

static uint8_t* scratch_top = ram_top;  // where the kept block starts, if there is one
static uint8_t* scratch_low = ram_top;
static uint8_t scratch_blocks = 0;
static size_t high_water = 0;

static void note_high_water() {
    if ((size_t) (ram_top - scratch_low) > high_water) {
        high_water = ram_top - scratch_low;
    }
}

#if PICO_ON_DEVICE
extern "C" void* _sbrk(int incr) {
    if (incr > (char*) scratch_low - heap_end) {
        return (void*) -1;
    }
    char* prev_heap_end = heap_end;
    heap_end += incr;
    return prev_heap_end;
}
#endif

size_t scratch_size() {
    return ram_top - floor();
}

size_t scratch_high_water() {
    return high_water;
}

void scratch_reset_high_water() {
    high_water = ram_top - scratch_low;
}

uint8_t* scratch_claim(uint8_t* low, size_t size) {
    if (low == NULL) {
        if (scratch_blocks == 0) {
            give_back_heap();
        }
    } else if (low != scratch_low) {
        return NULL;
    }
    if (size > (size_t) (scratch_low - floor())) {
        return NULL;
    }
    if (low == NULL) {
        scratch_blocks++;
    }
    scratch_low -= size;
    note_high_water();
    return scratch_low;
}

bool scratch_keep(scratch_piece_t* pieces, size_t npieces) {
    size_t total = 0;
    for (size_t i = 0; i < npieces; i++) {
        total += pieces[i].size;
    }
    if (scratch_blocks == 0) {
        give_back_heap();
    }
    // The pieces' blocks have to be all there is.
    size_t nin_scratch = 0;
    for (size_t i = 0; i < npieces; i++) {
        nin_scratch += (pieces[i].size > 0) && (pieces[i].data >= scratch_low) && (pieces[i].data < ram_top);
    }
    if ((scratch_top != ram_top) || (nin_scratch != scratch_blocks) || (npieces > 32) ||
        (total > (size_t) (ram_top - floor()))) {
        return false;
    }
    // The ones in scratch blocks go first, highest first, so that none lands on one that
    // hasn't moved yet. The rest go below them.
    uint8_t* dest = ram_top;
    uint32_t moved = 0;
    for (bool scratch : { true, false }) {
        while (true) {
            scratch_piece_t* next = NULL;
            for (size_t i = 0; i < npieces; i++) {
                scratch_piece_t& piece = pieces[i];
                bool in_scratch = (piece.data >= scratch_low) && (piece.data < ram_top);
                if (!(moved & (1u << i)) && (piece.size > 0) && (in_scratch == scratch) &&
                    ((next == NULL) || (piece.data > next->data))) {
                    next = &piece;
                }
            }
            if (next == NULL) {
                break;
            }
            dest -= next->size;
            memmove(dest, next->data, next->size);
            next->data = dest;
            moved |= 1u << (next - pieces);
        }
    }
    scratch_top = ram_top - total;
    scratch_low = scratch_top;
    scratch_blocks = 0;
    return true;
}

uint8_t* scratch_drop_kept(uint8_t* low, uint8_t* high) {
    scratch_top = ram_top;
    if ((low != NULL) && ((scratch_blocks != 1) || (low != scratch_low))) {
        return low;  // it has to stay where it is
    }
    if (low == NULL) {
        if (scratch_blocks == 0) {
            scratch_low = ram_top;
        }
        return NULL;
    }
    uint8_t* new_low = ram_top - (high - low);
    memmove(new_low, low, high - low);
    scratch_low = new_low;
    return new_low;
}

void scratch_release(uint8_t* low, uint8_t* high) {
    scratch_blocks--;
    if (scratch_blocks == 0) {
        scratch_low = scratch_top;
    } else if (low == scratch_low) {
        scratch_low = high;
    }
}
