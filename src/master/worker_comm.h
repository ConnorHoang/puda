#ifndef WORKER_COMM_H
#define WORKER_COMM_H

#include <stdbool.h>
#include "sharedtask_queue.h"

//initializes comms with all workers
void worker_comm_init(void);

//Sends a job (mem addr) to pio (and worker)
bool sendjob(uint32_t worker_id, const worker_job_t *job); 

//Gets result )mem adddr) from pio (and owrker)
bool get_result(uint32_t worker_id, worker_result_t *result);

bool worker_ready(uint32_t worker_id);

#endif
