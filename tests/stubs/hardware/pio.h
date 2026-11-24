#pragma once

#include <stdint.h>

struct pio_hw {
    int unused;
};
typedef struct pio_hw* PIO;

static pio_hw forged_ir_pio0_storage;
static PIO pio0 = &forged_ir_pio0_storage;

inline int pio_sm_is_rx_fifo_empty(PIO, uint) { return 1; }
inline uint32_t pio_sm_get_blocking(PIO, uint) { return 0; }
inline uint pio_add_program(PIO, const void*) { return 0; }
inline int pio_claim_unused_sm(PIO, bool) { return 0; }
