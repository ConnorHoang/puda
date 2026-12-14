#include <string.h>

#include "scheduler.h"
#include "worker_comm.h"
#include "pico/util/queue.h"

#define JOB_QUEUE_SIZE 8
#define RESULT_QUEUE_SIZE 8

static queue_t pending_jobs;
static queue_t completed_results;

static worker_t workers[NUM_WORKERS];

static uint32_t next_job_id = 0;

void scheduler_init(void) {
    queue_init(&pending_jobs, sizeof(worker_job_t), JOB_QUEUE_SIZE);
    queue_init(&completed_results, sizeof(worker_result_t), RESULT_QUEUE_SIZE);
    
    for (int i = 0; i < NUM_WORKERS; i++) {
        workers[i].status = IDLE;
        workers[i].current_job = 0;
    }
    
    worker_comm_init();
}

bool scheduler_submit(const mac_block_t *block) {
    if (block == NULL) { return false; }

    worker_job_t job;
    job.job_id = ++next_jobit;
    memcpy(&job.block, block, sizeof(mac_block_t))l
    return queue_try_add(&pending_jobs, &job);
}

bool scheduler_get_result(worker_result_t *result) {return queue_try_remove(&completed_results, result)};

void scheduler_run(void) {
    worker_result_t result;

    // First collect completed jobs.
    for (uint32_t i = 0; i < NUM_WORKERS; i++) {

        if (workers[i].status == WORKER_BUSY) {

            if (worker_get_result(i, &result)) {

                if (result.job_id == workers[i].current_job) {

                    queue_try_add(&completed_results, &result);

                    workers[i].status = WORKER_IDLE;
                }
            }
        }
    }

    // Assign pending jobs to available workers.
    for (uint32_t i = 0; i < NUM_WORKERS; i++) {

        if (workers[i].status != WORKER_IDLE) {
            continue;
        }

        if (!worker_is_ready(i)) {
            continue;
        }

        worker_job_t job;

        if (!queue_try_remove(&pending_jobs, &job)) {
            break;
        }

        if (worker_send_job(i, &job)) {

            workers[i].status = WORKER_BUSY;
            workers[i].current_job = job.job_id;

        } else {

            // Put the job back into the queue.
            queue_try_add(&pending_jobs, &job);
        }
    }
}
