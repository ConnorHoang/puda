#ifndef MAC_BLOCK_H
#define MAC_BLOCK_H

#include <stdint.h>

#include "bus_config.h"

typedef struct {
    int16_t a[BLOCK_LEN];
    int16_t b[BLOCK_LEN];
} mac_block_t;

#endif
