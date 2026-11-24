#ifndef HARDWARE_GPIO_H
#define HARDWARE_GPIO_H
#include <stdint.h>
typedef unsigned int uint;
enum { GPIO_OUT = 1, GPIO_IN = 0 };
static inline void gpio_init(uint) {}
static inline void gpio_set_dir(uint, int) {}
static inline void gpio_put(uint, int) {}
#endif
