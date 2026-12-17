
#ifndef BUS_CONFIG_H
#define BUS_CONFIG_H

#include <stdint.h>

#define NUM_WORKERS 3

#define DATA_WIDTH 4
#define BLOCK_LEN 64

#define NIBBLES_PER_WORD 8

#define BLOCK_NIBBLES (BLOCK_LEN * 2 * 4)
#define BLOCK_WORDS (BLOCK_NIBBLES / NIBBLES_PER_WORD)

#define RESULT_NIBBLES 16
#define RESULT_WORDS (RESULT_NIBBLES / 8)

//master-side connections (GP6..9 reserved for SD card SPI on PIO2)
#define WORKER1_DATA_BASE 10
#define WORKER1_CLOCK 14
#define WORKER1_READY 15

#define WORKER2_DATA_BASE 16
#define WORKER2_CLOCK 20
#define WORKER2_READY 21

#define WORKER3_DATA_BASE 0
#define WORKER3_CLOCK 4
#define WORKER3_READY 5

//worker-side connections
#define WORKER_DATA_BASE 10
#define WORKER_CLOCK 14
#define WORKER_READY 15

#define CLOCK_DELAY 31

typedef struct {
    uint8_t data_base;
    uint8_t clock_pin;
    uint8_t ready_pin;
} worker_pins_t;

static const worker_pins_t worker_pins[NUM_WORKERS] = {
    {WORKER1_DATA_BASE, WORKER1_CLOCK, WORKER1_READY},
    {WORKER2_DATA_BASE, WORKER2_CLOCK, WORKER2_READY},
    {WORKER3_DATA_BASE, WORKER3_CLOCK, WORKER3_READY}
};

#endif



