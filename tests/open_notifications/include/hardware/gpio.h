#pragma once
#include <stdint.h>
#define GPIO_OUT 1
#ifdef __cplusplus
extern "C" {
#endif
void gpio_init(unsigned pin);
void gpio_set_dir(unsigned pin, int dir);
void gpio_put(unsigned pin, int value);
#ifdef __cplusplus
}
#endif
