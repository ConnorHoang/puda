#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <stdbool.h>
#include <stdint.h>

bool scheduler_init(void);

bool scheduler_start(
    const int16_t *A,
    const int16_t *B,
    int64_t *C,
    uint32_t rows,
    uint32_t inner,
    uint32_t cols
);

void scheduler_run(void);

bool scheduler_is_complete(void);

void scheduler_print_status(void);

#endif
