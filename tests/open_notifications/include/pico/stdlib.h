#pragma once
#include <stdint.h>
typedef unsigned int uint;
#ifdef __cplusplus
extern "C" {
#endif
void stdio_init_all(void);
void sleep_ms(uint32_t ms);
#ifdef __cplusplus
}
#endif
