#pragma once
#include <stdint.h>

#include "hardware/pio.h"
#include "nibble_rx.pio.h"

#define BLOCK_LEN 64 // pairs of vals
#define DATA_BASE 10
#define CLOCK 14
#define READY 15
#define NIBBS_LENGTH (BLOCK_LEN * 2 * 4)   // nibbs per block, 2 x 16 bit vals
#define WORDS_PER_BLOCK (NIBBS_LENGTH / 8) // how data is recieved?

typedef struct {
  int16_t a[BLOCK_LEN];
  int16_t b[BLOCK_LEN];
} mac_block_t;

void configure_pio(PIO pio, uint sm, uint offset);
void configure_tx_pio(PIO pio, uint sm, uint offset);
void send_u64_pio(PIO pio, uint sm, uint64_t value);
void receive_block_pio_dma(PIO pio, uint sm, int dma_channel,
                           mac_block_t *block);
