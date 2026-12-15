#include "worker_comm.h"
#include <stddef.h>
#include "master_bus.h"

bool worker_comm_init(void) {
    return master_bus_init();
}

bool worker_comm_worker_ready(uint32_t worker_id) {
    return master_bus_worker_ready(worker_id);
}

bool worker_comm_send_job(
    uint32_t worker_id,
    const worker_job_t *job
) {
    if (job == NULL) {
        return false;
    }

    return master_bus_start_send(worker_id, &job->block);
}

bool worker_comm_start_receive(uint32_t worker_id) {
    return master_bus_start_receive(worker_id);
}

bool worker_comm_is_done(uint32_t worker_id) {
    return master_bus_is_done(worker_id);
}

bool worker_comm_get_result(
    uint32_t worker_id,
    int64_t *result
) {
    return master_bus_get_result(worker_id, result);
}

void worker_comm_release(uint32_t worker_id) {
    master_bus_release(worker_id);
}
