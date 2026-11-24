#pragma once

#include "hardware/pio.h"

inline void ir_timing_program_init(PIO pio, uint sm, uint offset, uint pin) {
    (void)pio;
    (void)sm;
    (void)offset;
    (void)pin;
}

/* pio_add_program only needs the address of this object. */
struct ir_timing_program_holder {
    int unused;
};

inline ir_timing_program_holder ir_timing_program{};
