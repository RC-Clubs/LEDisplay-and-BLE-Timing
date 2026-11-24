#pragma once

#include <stdint.h>

struct btstack_timer_source {
    uint32_t timeout;
    void (*process)(struct btstack_timer_source* ts);
};
typedef struct btstack_timer_source btstack_timer_source_t;

void btstack_run_loop_set_timer_handler(btstack_timer_source_t* ts,
                                        void (*process)(btstack_timer_source_t*));
void btstack_run_loop_set_timer(btstack_timer_source_t* ts, uint32_t timeout_ms);
void btstack_run_loop_add_timer(btstack_timer_source_t* ts);
void btstack_run_loop_execute(void);
