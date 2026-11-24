#pragma once

#include "hardware/pio.h"

// Stand-in for the header pico_generate_pio_header emits from ir_timing.pio.
// The timing model lives in the test, transcribed from that program.
extern const pio_program_t ir_timing_program;

static inline void ir_timing_program_init(PIO pio, uint sm, uint offset, uint pin) {
    (void)pio;
    (void)sm;
    (void)offset;
    (void)pin;
}
