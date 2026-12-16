#ifndef _MALLOC_GUARD_H_
#define _MALLOC_GUARD_H_

// Builds with MEMORY_CHECKS: nothing is supposed to be allocated once the main loop
// runs, everything has a fixed home by then. These builds catch allocations that
// happen anyway and report where they came from, on the console and in the config
// tool's log. In other builds these do nothing.

// Call once, just before the main loop. It checks that it can see allocations first.
void malloc_guard_arm();
// Call from the main loop: reports allocations it hasn't reported yet.
void malloc_guard_report();

#endif
