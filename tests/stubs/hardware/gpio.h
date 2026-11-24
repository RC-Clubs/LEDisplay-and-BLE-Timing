#pragma once

#include "pico/types.h"

#define GPIO_OUT 1
#define GPIO_IN  0

inline void gpio_init(uint gpio) { (void)gpio; }

inline void gpio_set_dir(uint gpio, int dir) {
    (void)gpio;
    (void)dir;
}

inline void gpio_put(uint gpio, int value) {
    (void)gpio;
    (void)value;
}
