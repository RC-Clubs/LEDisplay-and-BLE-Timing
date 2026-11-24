#pragma once

inline void multicore_launch_core1(void (*entry)(void)) {
    (void)entry;
}
