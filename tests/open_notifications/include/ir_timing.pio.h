#pragma once
#include "hardware/pio.h"
struct pio_program {
    const uint16_t* instructions;
    uint8_t length;
    int8_t origin;
};
#ifdef __cplusplus
extern "C" {
#endif
extern struct pio_program ir_timing_program;
#ifdef __cplusplus
}
#endif
#ifdef __cplusplus
extern "C" {
#endif
void ir_timing_program_init(PIO pio, unsigned sm, unsigned offset, unsigned pin);
#ifdef __cplusplus
}
#endif
