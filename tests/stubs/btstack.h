#pragma once

#include <stdint.h>

struct btstack_timer_source {
    int unused;
};
typedef struct btstack_timer_source btstack_timer_source_t;

inline void btstack_run_loop_set_timer_handler(
    btstack_timer_source_t*, void (*)(btstack_timer_source_t*)) {}
inline void btstack_run_loop_set_timer(btstack_timer_source_t*, uint32_t) {}
inline void btstack_run_loop_add_timer(btstack_timer_source_t*) {}
inline void btstack_run_loop_execute() {}
