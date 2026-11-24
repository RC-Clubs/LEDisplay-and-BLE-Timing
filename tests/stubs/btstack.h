#pragma once

#include <stdint.h>

typedef struct btstack_timer_source {
    int unused;
} btstack_timer_source_t;

typedef void (*btstack_timer_handler_t)(btstack_timer_source_t* ts);

inline void btstack_run_loop_set_timer_handler(btstack_timer_source_t* ts,
                                              btstack_timer_handler_t handler) {
    (void)ts;
    (void)handler;
}

inline void btstack_run_loop_set_timer(btstack_timer_source_t* ts, uint32_t timeout_ms) {
    (void)ts;
    (void)timeout_ms;
}

inline void btstack_run_loop_add_timer(btstack_timer_source_t* ts) {
    (void)ts;
}

inline void btstack_run_loop_execute(void) {}
