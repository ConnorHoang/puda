#include "scheduler.h"

#include <stddef.h>
#include <string.h>

#include "worker_comm.h"
//#include "sharedtask_queue.h"

#include "bus_config.h"
#include "mac_block.h"

// --------------------------------------------------
// Worker states
// --------------------------------------------------

typedef enum {
    WORKER_IDLE,             // Ready to receive a job.
    WORKER_SENDING,          // Master is sending a job.
    WORKER_BUSY,             // Worker is computing.
    WORKER_RECEIVING_RESULT, // Master is receiving the result.
    WORKER_WAITING_FOR_READY // Waiting for worker to rearm.
} worker_state_t;


// Information tracked for each worker.
typedef struct {
    worker_state_t state;
    uint32_t output_index;
} worker_t;

static worker_t workers[NUM_WORKERS];


// --------------------------------------------------
// Matrix state
// --------------------------------------------------

static const int16_t *matrix_A;
static const int16_t *matrix_B;
static int64_t *matrix_C;

static uint32_t matrix_rows;
static uint32_t matrix_inner;
static uint32_t matrix_cols;

static uint32_t chunks_per_output;
static uint32_t total_jobs;

static uint32_t next_job;
static uint32_t completed_jobs;


// --------------------------------------------------
// Generate a job
// --------------------------------------------------

static void generate_job(
    uint32_t job_index,
    worker_job_t *job,
    uint32_t *output_index
) {
    uint32_t output = job_index / chunks_per_output;
    uint32_t chunk = job_index % chunks_per_output;

    uint32_t row = output / matrix_cols;
    uint32_t col = output % matrix_cols;

    uint32_t k_start = chunk * BLOCK_LEN;

    job->job_id = job_index;

    for (uint32_t i = 0; i < BLOCK_LEN; i++) {

        uint32_t k = k_start + i;

        if (k < matrix_inner) {
            job->block.a[i] =
                matrix_A[row * matrix_inner + k];

            job->block.b[i] =
                matrix_B[k * matrix_cols + col];
        }
        else {
            // Zero-pad the final partial block.
            job->block.a[i] = 0;
            job->block.b[i] = 0;
        }
    }

    *output_index = output;
}


// --------------------------------------------------
// Initialization
// --------------------------------------------------

bool scheduler_init(void) {

    memset(workers, 0, sizeof(workers));

    for (uint32_t i = 0; i < NUM_WORKERS; i++) {
        workers[i].state = WORKER_WAITING_FOR_READY;
    }

    return worker_comm_init();
}


// --------------------------------------------------
// Start matrix multiplication
// --------------------------------------------------

bool scheduler_start(
    const int16_t *A,
    const int16_t *B,
    int64_t *C,
    uint32_t rows,
    uint32_t inner,
    uint32_t cols
) {
    if (A == NULL || B == NULL || C == NULL) {
        return false;
    }

    if (rows == 0 || inner == 0 || cols == 0) {
        return false;
    }

    uint32_t chunks =
        (inner + BLOCK_LEN - 1) / BLOCK_LEN;

    uint64_t jobs =
        (uint64_t)rows * cols * chunks;

    if (jobs > UINT32_MAX) {
        return false;
    }

    matrix_A = A;
    matrix_B = B;
    matrix_C = C;

    matrix_rows = rows;
    matrix_inner = inner;
    matrix_cols = cols;

    chunks_per_output = chunks;
    total_jobs = (uint32_t)jobs;

    next_job = 0;
    completed_jobs = 0;

    memset(C, 0, (size_t)rows * cols * sizeof(int64_t));

    for (uint32_t i = 0; i < NUM_WORKERS; i++) {
        workers[i].state = WORKER_WAITING_FOR_READY;
        workers[i].output_index = 0;
    }

    return true;
}


// --------------------------------------------------
// Dispatch a job
// --------------------------------------------------

static void dispatch_job(uint32_t worker_id) {

    if (next_job >= total_jobs) {
        return;
    }

    worker_job_t job;
    uint32_t output_index;

    generate_job(next_job, &job, &output_index);

    if (!worker_comm_send_job(worker_id, &job)) {
        return;
    }

    workers[worker_id].output_index = output_index;
    workers[worker_id].state = WORKER_SENDING;

    next_job++;
}


// --------------------------------------------------
// Service one worker
// --------------------------------------------------

static void service_worker(uint32_t worker_id) {

    worker_t *worker = &workers[worker_id];

    switch (worker->state) {

        // ------------------------------------------
        // Worker is ready for a job.
        // ------------------------------------------

        case WORKER_IDLE:

            if (next_job < total_jobs &&
                worker_comm_worker_ready(worker_id)) {

                dispatch_job(worker_id);
            }

            break;


        // ------------------------------------------
        // Wait for the outgoing transfer to finish.
        // ------------------------------------------

        case WORKER_SENDING:

            if (worker_comm_is_done(worker_id)) {

                worker_comm_release(worker_id);

                worker->state = WORKER_BUSY;
            }

            break;


        // ------------------------------------------
        // Worker is computing.
        // READY now means its result is available.
        // ------------------------------------------

        case WORKER_BUSY:

            if (worker_comm_worker_ready(worker_id)) {

                if (worker_comm_start_receive(worker_id)) {
                    worker->state = WORKER_RECEIVING_RESULT;
                }
            }

            break;


        // ------------------------------------------
        // Wait for the result transfer.
        // ------------------------------------------

        case WORKER_RECEIVING_RESULT: {

            if (!worker_comm_is_done(worker_id)) {
                break;
            }

            int64_t result;

            if (!worker_comm_get_result(worker_id, &result)) {
                break;
            }

            worker_comm_release(worker_id);

            matrix_C[worker->output_index] += result;

            completed_jobs++;

            worker->state = WORKER_WAITING_FOR_READY;

            break;
        }


        // ------------------------------------------
        // Wait until the worker rearms its receiver.
        // ------------------------------------------

        case WORKER_WAITING_FOR_READY:

            if (worker_comm_worker_ready(worker_id)) {
                worker->state = WORKER_IDLE;
            }

            break;
    }
}


// --------------------------------------------------
// Main scheduler loop
// --------------------------------------------------

void scheduler_run(void) {

    for (uint32_t i = 0; i < NUM_WORKERS; i++) {
        service_worker(i);
    }
}


// --------------------------------------------------
// Completion check
// --------------------------------------------------

bool scheduler_is_complete(void) {

    return (
        total_jobs > 0 &&
        next_job == total_jobs &&
        completed_jobs == total_jobs
    );
}
