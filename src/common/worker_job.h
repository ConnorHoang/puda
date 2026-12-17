#ifndef WORKER_JOB_H
#define WORKER_JOB_H

#include <stdint.h>

#include "mac_block.h"

typedef struct {
    uint32_t job_id;
    mac_block_t block;
} worker_job_t;

#endif
