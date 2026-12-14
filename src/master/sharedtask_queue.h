#ifndef SHAREDTASK_QUEUE_H
#define SHAREDTASK_QUEUE_H

#include <stdint.h>

#define NUM_WORKERS 3
#define BLOCK_LEN 64

typedef struct {
    int16_t a[BLOCK_LEN];
    int16_t b[BLOCK_LEN];
} mac_block_t;

typedef struct {
    uint32T jobid;
    mac_block_t block;
} worker_jobt;

typedef enum {WORKER_FREE, WORKER_BUSY} worker_status_t;

typedef struct {
    worker_status_t status;
    uint32_t currentjob;
} worker_t;

#endif
