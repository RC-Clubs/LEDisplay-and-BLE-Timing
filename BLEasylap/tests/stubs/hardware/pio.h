#pragma once

#include "pico/stdlib.h"

struct pio_hw {};
typedef struct pio_hw* PIO;

typedef struct {
    const uint16_t* instructions;
    uint8_t length;
    int8_t origin;
} pio_program_t;

extern PIO pio0;

uint pio_add_program(PIO pio, const pio_program_t* program);
int pio_claim_unused_sm(PIO pio, bool required);
bool pio_sm_is_rx_fifo_empty(PIO pio, uint sm);
uint32_t pio_sm_get_blocking(PIO pio, uint sm);
