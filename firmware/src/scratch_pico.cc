#include <malloc.h>
#include <string.h>

#include "scratch.h"

// The heap grows up from the end of our static data and the scratch area grows down from
// the end of RAM. The SDK's _sbrk() is weak, ours doesn't let the heap grow into the
// scratch area. Not thread safe, the scratch area is only used from the main loop.

extern "C" char end;  // set by the linker
extern "C" char __StackLimit;

static char* heap_end = &end;
static uint8_t* const ram_top = (uint8_t*) &__StackLimit;
static uint8_t* scratch_top = (uint8_t*) &__StackLimit;  // where the kept block starts, if there is one
static uint8_t* scratch_low = (uint8_t*) &__StackLimit;
static uint8_t scratch_blocks = 0;

extern "C" void* _sbrk(int incr) {
    if (incr > (char*) scratch_low - heap_end) {
        return (void*) -1;
    }
    char* prev_heap_end = heap_end;
    heap_end += incr;
    return prev_heap_end;
}

uint8_t* scratch_claim(uint8_t* low, size_t size) {
    if (low == NULL) {
        if (scratch_blocks == 0) {
            // Give back what's free at the top of the heap.
            malloc_trim(0);
        }
    } else if (low != scratch_low) {
        return NULL;
    }
    if (size > (size_t) (scratch_low - (uint8_t*) heap_end)) {
        return NULL;
    }
    if (low == NULL) {
        scratch_blocks++;
    }
    scratch_low -= size;
    return scratch_low;
}

bool scratch_keep(scratch_piece_t* pieces, size_t npieces) {
    size_t total = 0;
    for (size_t i = 0; i < npieces; i++) {
        total += pieces[i].size;
    }
    if (scratch_blocks == 0) {
        malloc_trim(0);
    }
    // The pieces' blocks have to be all there is.
    size_t nin_scratch = 0;
    for (size_t i = 0; i < npieces; i++) {
        nin_scratch += (pieces[i].size > 0) && (pieces[i].data >= scratch_low) && (pieces[i].data < ram_top);
    }
    if ((scratch_top != ram_top) || (nin_scratch != scratch_blocks) || (npieces > 32) ||
        (total > (size_t) (ram_top - (uint8_t*) heap_end))) {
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
