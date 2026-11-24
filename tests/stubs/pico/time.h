#pragma once

#include "pico/types.h"

/* Host stand-in for the RP2040 timer. time_us_64() is a monotonic
   microsecond counter; the test advances host_time_us() directly.
   get_absolute_time / us_to_ms / to_ms_since_boot follow pico-sdk
   src/common/pico_time/include/pico/time.h (master): microseconds
   divided by 1000, narrowed to uint32_t. */

inline uint64_t& host_time_us() {
    static uint64_t us = 0;
    return us;
}

inline uint64_t time_us_64(void) {
    return host_time_us();
}

static inline absolute_time_t get_absolute_time(void) {
    absolute_time_t t;
    update_us_since_boot(&t, time_us_64());
    return t;
}

static inline uint32_t us_to_ms(uint64_t us) {
    if (us >> 32u) {
        return (uint32_t)(us / 1000u);
    } else {
        return ((uint32_t)us) / 1000u;
    }
}

static inline uint32_t to_ms_since_boot(absolute_time_t t) {
    uint64_t us = to_us_since_boot(t);
    return us_to_ms(us);
}
