#include <malloc.h>

#include "scratch.h"

// The heap grows up from the end of our static data and the scratch area grows down from
// the end of RAM. The SDK's _sbrk() is weak, ours doesn't let the heap grow into the
// scratch area. Not thread safe, the scratch area is only used from the main loop.

extern "C" char end;  // set by the linker
extern "C" char __StackLimit;

static char* heap_end = &end;
static uint8_t* const scratch_top = (uint8_t*) &__StackLimit;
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

void scratch_release(uint8_t* low, uint8_t* high) {
    scratch_blocks--;
    if (scratch_blocks == 0) {
        scratch_low = scratch_top;
    } else if (low == scratch_low) {
        scratch_low = high;
    }
}
