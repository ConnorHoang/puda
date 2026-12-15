#ifndef WORKER_COMM_H
#define WORKER_COMM_H

#include <stdbool.h>
#include <stdint.h>

#include "worker_job.h"

bool worker_comm_init(void);

bool worker_comm_worker_ready(uint32_t worker_id);

bool worker_comm_send_job(
    uint32_t worker_id,
    const worker_job_t *job
);

bool worker_comm_start_receive(uint32_t worker_id);

bool worker_comm_is_done(uint32_t worker_id);

bool worker_comm_get_result(
    uint32_t worker_id,
    int64_t *result
);

void worker_comm_release(uint32_t worker_id);

#endif
