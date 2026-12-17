#include "compute.h"
#include <stddef.h>

int64_t compute_mac_block(const mac_block_t *block) {
    if (block == NULL) {
        return 0;
    }

    int64_t accumulator = 0;

    for (uint32_t i = 0; i < BLOCK_LEN; i++) {
        accumulator += (int64_t)block->a[i] * block->b[i];
    }

    return accumulator;
}

