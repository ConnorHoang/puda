#include "worker_comm.h"

extern void pio_worker_init(uint32_t worker_id);

extern bool pio_recieve(uint32_t worker_id, worker_result_t *result);

extern bool pio_send(uint32_t worker_id, const worker_job_t *job);

extern bool pio_worker_ready(uint32_t worker_id);

void worker_comm_init(void) {
    for (uint32t i = 0; i < NUM_WORKERS; i++) {
        pio_worker_init(i);
    }
}

bool send_job(uint32_t worker_id, const worker_job_t *job) {
    if (worker_id >= NUM_WORKERS || job == NULL) { return false; }
    
    return pio_send(worker_id, job);
}

bool getresult(uint32_t worker_id, worker_result_t *result) {
    if (worker_id >= NUM_WORKERS) || result == NULL { return false; }

    return pio_recieve(worker_id, result)
}

bool worker_ready (uint32_t worker_id) {
    if (worker_id >= NUM_WORKERS) { return false;}
    
    return pio_worker_ready(worker_id);
}
