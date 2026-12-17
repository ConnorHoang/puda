#ifndef WORKER_BUS_H
#define WORKER_BUS_H

#include <stdbool.h>
#include <stdint.h>

#include "../common/mac_block.h"

bool worker_bus_init(void);

// Wait for a job from the master.
// This function blocks until the entire block arrives.
bool worker_bus_wait_for_job(mac_block_t *block);

// Transmit a computed result to the master.
// This function blocks until the transfer finishes.
bool worker_bus_send_result(int64_t result);

#endif
