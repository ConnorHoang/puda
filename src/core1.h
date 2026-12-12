#pragma once // include once per .c file, prevents redefinition errors
#include <stdint.h>

typedef int64_t (*core1_job_fn)(const void *arg);

void core1_init(void);
int core1_submit(core1_job_fn func, const void *arg);    // 0: queue full
int core1_collect(int64_t *result, uint32_t timeout_ms); // 0: timed out
