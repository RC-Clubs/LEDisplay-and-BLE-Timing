#pragma once

#include "pico/stdlib.h"

#define GPIO_OUT 1
#define GPIO_IN 0

void gpio_init(uint pin);
void gpio_set_dir(uint pin, int dir);
void gpio_put(uint pin, int value);
