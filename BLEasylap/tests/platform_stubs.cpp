#include "pico/stdlib.h"
#include "pico/time.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "ir_timing.pio.h"
#include "btstack.h"
#include "pico/multicore.h"
#include "ble_server.h"

#include <cstdint>

PIO pio0 = nullptr;

static const uint16_t k_no_instructions[] = {0};
const pio_program_t ir_timing_program = {k_no_instructions, 0, -1};

void stdio_init_all(void) {}
void sleep_ms(uint32_t) {}

absolute_time_t get_absolute_time(void) { return 0; }
uint32_t to_ms_since_boot(absolute_time_t) { return 0; }

void gpio_init(uint) {}
void gpio_set_dir(uint, int) {}
void gpio_put(uint, int) {}

uint pio_add_program(PIO, const pio_program_t*) { return 0; }
int pio_claim_unused_sm(PIO, bool) { return 0; }
bool pio_sm_is_rx_fifo_empty(PIO, uint) { return true; }
uint32_t pio_sm_get_blocking(PIO, uint) { return 0; }

void btstack_run_loop_set_timer_handler(btstack_timer_source_t*,
                                        void (*)(btstack_timer_source_t*)) {}
void btstack_run_loop_set_timer(btstack_timer_source_t*, uint32_t) {}
void btstack_run_loop_add_timer(btstack_timer_source_t*) {}
void btstack_run_loop_execute(void) {}

void multicore_launch_core1(void (*)(void)) {}

void BLEServer::init() {}
void BLEServer::sendNotification(const uint8_t*, uint16_t) {}
bool BLEServer::isConnected() const { return false; }
void BLEServer::handleWrite(const uint8_t*, uint16_t) {}
BLEServer ble_server;
