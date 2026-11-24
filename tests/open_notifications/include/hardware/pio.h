#pragma once
#include <stdint.h>
struct pio_inst { int id; };
typedef struct pio_inst* PIO;
#ifdef __cplusplus
extern "C" {
#endif
extern struct pio_inst pio0_storage;
#ifdef __cplusplus
}
#endif
#define pio0 (&pio0_storage)
#ifdef __cplusplus
extern "C" {
#endif
unsigned pio_add_program(PIO pio, const void* program);
int pio_claim_unused_sm(PIO pio, bool required);
bool pio_sm_is_rx_fifo_empty(PIO pio, unsigned sm);
uint32_t pio_sm_get_blocking(PIO pio, unsigned sm);
#ifdef __cplusplus
}
#endif
