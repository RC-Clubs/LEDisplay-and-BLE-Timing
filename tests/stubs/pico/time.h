#pragma once

#include <stdint.h>

// Host stand-in for the Pico timebase. processPacket and debounceCheck both
// read milliseconds through these two calls; the test advances one clock.
inline uint64_t& forged_ir_time_us() {
    static uint64_t us = 60000ull * 1000ull;
    return us;
}

typedef uint64_t absolute_time_t;

inline absolute_time_t get_absolute_time() {
    return forged_ir_time_us();
}

inline uint32_t to_ms_since_boot(absolute_time_t t) {
    return static_cast<uint32_t>(t / 1000ull);
}
