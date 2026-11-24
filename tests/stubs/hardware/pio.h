#pragma once

#include "pico/types.h"

#include <csetjmp>

typedef struct pio_hw {
    int unused;
} *PIO;

inline PIO pio0 = nullptr;

/* Raw rising-edge intervals queued for core1_entry(). The firmware PIO
   program pushes an under-count and core1 adds 4 before decodeIR(). */
struct HostIrFifo {
    uint32_t data[96];
    unsigned count;
    unsigned rd;
    int escape;
    jmp_buf jmp;
};

inline HostIrFifo& host_ir_fifo() {
    static HostIrFifo fifo{};
    return fifo;
}

inline void host_ir_fifo_reset() {
    HostIrFifo& fifo = host_ir_fifo();
    fifo.count = 0;
    fifo.rd = 0;
}

inline void host_ir_fifo_push(uint32_t raw) {
    HostIrFifo& fifo = host_ir_fifo();
    fifo.data[fifo.count++] = raw;
}

inline bool pio_sm_is_rx_fifo_empty(PIO pio, uint sm) {
    (void)pio;
    (void)sm;
    HostIrFifo& fifo = host_ir_fifo();
    if (fifo.rd >= fifo.count) {
        if (fifo.escape) {
            longjmp(fifo.jmp, 1);
        }
        return true;
    }
    return false;
}

inline uint32_t pio_sm_get_blocking(PIO pio, uint sm) {
    (void)pio;
    (void)sm;
    HostIrFifo& fifo = host_ir_fifo();
    return fifo.data[fifo.rd++];
}

inline uint pio_add_program(PIO pio, const void* program) {
    (void)pio;
    (void)program;
    return 0;
}

inline int pio_claim_unused_sm(PIO pio, bool required) {
    (void)pio;
    (void)required;
    return 0;
}
