#include "malloc_guard.h"

#ifdef MEMORY_CHECKS

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "message_log.h"
#include "platform.h"

// The linker sends the allocator's entry points here (-Wl,--wrap, see the CMakeLists).
// On the Pico variants they're newlib's reentrant ones, which malloc() and operator new
// end up in. On Zephyr they're its libc's malloc() and friends.

static volatile bool armed = false;
static bool works = false;  // what the check in malloc_guard_arm() found
static uint64_t next_status = 0;
static volatile uint32_t count = 0;  // allocations since we were armed
static uint32_t report_total_at = 1;  // doubles, so that something that allocates every frame doesn't flood the log

// The first few places they came from (distinct callers), for reporting.
#define SITES 8
struct site_t {
    void* caller;
    uint32_t size;
    uint32_t count;
};
static site_t sites[SITES];
static volatile uint8_t nsites = 0;
static uint8_t nsites_reported = 0;

static void note(void* caller, size_t size) {
    if (!armed) {
        return;
    }
    count++;
    for (uint8_t i = 0; i < nsites; i++) {
        if (sites[i].caller == caller) {
            sites[i].count++;
            return;
        }
    }
    if (nsites < SITES) {
        sites[nsites] = { .caller = caller, .size = (uint32_t) size, .count = 1 };
        nsites++;
    }
}

#if PICO_ON_DEVICE
#include <reent.h>

extern "C" {
void* __real__malloc_r(struct _reent* r, size_t size);
void* __real__calloc_r(struct _reent* r, size_t n, size_t size);
void* __real__realloc_r(struct _reent* r, void* p, size_t size);
void* __real__memalign_r(struct _reent* r, size_t align, size_t size);

void* __wrap__malloc_r(struct _reent* r, size_t size) {
    note(__builtin_return_address(0), size);
    return __real__malloc_r(r, size);
}
void* __wrap__calloc_r(struct _reent* r, size_t n, size_t size) {
    note(__builtin_return_address(0), n * size);
    return __real__calloc_r(r, n, size);
}
void* __wrap__realloc_r(struct _reent* r, void* p, size_t size) {
    note(__builtin_return_address(0), size);
    return __real__realloc_r(r, p, size);
}
void* __wrap__memalign_r(struct _reent* r, size_t align, size_t size) {
    note(__builtin_return_address(0), size);
    return __real__memalign_r(r, align, size);
}
}
#else
extern "C" {
void* __real_malloc(size_t size);
void* __real_calloc(size_t n, size_t size);
void* __real_realloc(void* p, size_t size);
void* __real_aligned_alloc(size_t align, size_t size);

void* __wrap_malloc(size_t size) {
    note(__builtin_return_address(0), size);
    return __real_malloc(size);
}
void* __wrap_calloc(size_t n, size_t size) {
    note(__builtin_return_address(0), n * size);
    return __real_calloc(n, size);
}
void* __wrap_realloc(void* p, size_t size) {
    note(__builtin_return_address(0), size);
    return __real_realloc(p, size);
}
void* __wrap_aligned_alloc(size_t align, size_t size) {
    note(__builtin_return_address(0), size);
    return __real_aligned_alloc(align, size);
}
}
#endif

void malloc_guard_arm() {
    // That we see both kinds.
    armed = true;
    void* volatile p = malloc(4);
    free(p);
    uint8_t* volatile q = new uint8_t[4];
    delete[] q;
    works = (count == 2);
    armed = false;
    count = 0;
    nsites = 0;
    printf("Memory checks: %s\n", works ? "allocations are watched from now on" : "CAN'T SEE ALLOCATIONS");
    log_message(LogType::GENERAL, "Memory checks: %s", works ? "allocations are watched from now on" : "CAN'T SEE ALLOCATIONS");
    armed = true;
}

void malloc_guard_report() {
    // Now and then, in case the one at boot got lost (nobody listening yet).
    uint64_t now = get_time();
    if (now >= next_status) {
        next_status = now + 30000000;
        armed = false;
        printf("Memory checks: %s, %lu allocations after boot\n", works ? "watching" : "CAN'T SEE ALLOCATIONS", (unsigned long) count);
        log_message(LogType::GENERAL, "Memory checks: %s, %lu allocations after boot", works ? "watching" : "CAN'T SEE ALLOCATIONS", (unsigned long) count);
        armed = true;
    }
    if ((nsites_reported == nsites) && (count < report_total_at)) {
        return;
    }
    // So that if reporting allocates, it isn't reported again and again.
    armed = false;
    while (report_total_at <= count) {
        report_total_at *= 2;
    }
    while (nsites_reported < nsites) {
        const site_t& site = sites[nsites_reported++];
        printf("Allocated after boot: %lu bytes from %p\n", (unsigned long) site.size, site.caller);
        log_message(LogType::GENERAL, "Allocated after boot: %lu bytes from %p", (unsigned long) site.size, site.caller);
    }
    printf("Allocations after boot: %lu\n", (unsigned long) count);
    log_message(LogType::GENERAL, "Allocations after boot: %lu", (unsigned long) count);
    armed = true;
}

#else

void malloc_guard_arm() {
}

void malloc_guard_report() {
}

#endif
