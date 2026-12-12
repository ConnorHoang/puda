#pragma once // include once per .c file, prevents redefinition errors
#include <stdint.h>

typedef int32_t (*core1_job_fn)(int32_t);

void core1_init(void);
int core1_submit(core1_job_fn func, int32_t data);       // 0: queue full
int core1_collect(int32_t *result, uint32_t timeout_ms); // 0: timed out
