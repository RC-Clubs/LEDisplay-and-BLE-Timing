#pragma once

// The generated PIO header only supplies the edge-timer program. Bit decisions
// happen in decodeIR, which the test calls with the interval core 1 would
// pass after the firmware's +4 correction.
struct ir_timing_program_t {
    int unused;
};
static ir_timing_program_t ir_timing_program;

inline void ir_timing_program_init(PIO, unsigned, unsigned, unsigned) {}
