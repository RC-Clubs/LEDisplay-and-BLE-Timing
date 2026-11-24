#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef unsigned int uint;

/* Pico SDK 2.x default: absolute_time_t is microseconds since boot.
   PICO_OPAQUE_ABSOLUTE_TIME_T stays 0, so the value is a plain uint64_t. */
typedef uint64_t absolute_time_t;

static inline uint64_t to_us_since_boot(absolute_time_t t) {
    return t;
}

static inline void update_us_since_boot(absolute_time_t* t, uint64_t us_since_boot) {
    *t = us_since_boot;
}
