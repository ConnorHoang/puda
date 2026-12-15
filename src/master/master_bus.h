#ifndef MASTER_BUS_H
#define MASTER_BUS_H

#include <stdbool.h>
#include <stdint.h>

#include "../common/mac_block.h"

bool master_bus_init(void);

// Check whether a worker has asserted its READY signal.
bool master_bus_worker_ready(uint8_t worker_id);

// Start sending a block to a worker.
bool master_bus_start_send(
    uint8_t worker_id,
    const mac_block_t *block
);

// Start receiving a 64-bit result from a worker.
bool master_bus_start_receive(uint8_t worker_id);

// Nonblocking completion check.
bool master_bus_is_done(uint8_t worker_id);

// Retrieve the received result.
bool master_bus_get_result(
    uint8_t worker_id,
    int64_t *result
);

// Stop the state machines and release the channel.
void master_bus_release(uint8_t worker_id);

#endif
