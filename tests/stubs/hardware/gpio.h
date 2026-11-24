#pragma once

#include <stdint.h>

#define GPIO_OUT 1

inline void gpio_init(unsigned) {}
inline void gpio_set_dir(unsigned, int) {}
inline void gpio_put(unsigned, int) {}
