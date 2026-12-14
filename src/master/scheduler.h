#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <stdbool.h>
#include "sharedtask_queue.h"

void scheduler_init(void);

bool scheduler_submit(const mac_block_t *block);

void scheduler_run(void);

bool scheduler_getResult(worker_result_t *result);

#endif
