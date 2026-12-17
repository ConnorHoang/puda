#ifndef NIBBLE_BUS_H
#define NIBBLE_BUS_H

#include <stdint.h>

#include "mac_block.h"

void nibble_pack_block(
    const mac_block_t *block,
    uint32_t words[BLOCK_WORDS]
);

void nibble_unpack_block(
    const uint32_t words[BLOCK_WORDS],
    mac_block_t *block
);

void nibble_pack_result(
    int64_t result,
    uint32_t words[RESULT_WORDS]
);

int64_t nibble_unpack_result(
    const uint32_t words[RESULT_WORDS]
);

#endif
