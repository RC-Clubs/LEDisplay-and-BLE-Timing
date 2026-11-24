#pragma once

#include <stdint.h>

inline void stdio_init_all(void) {}

inline void sleep_ms(uint32_t ms) {
    (void)ms;
}
