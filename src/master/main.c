#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "drivers/sd_card.h"

#include "scheduler.h"
#include "core1.h"

#define ROWS 2
#define INNER 64
#define COLS 2

int16_t A[ROWS * INNER];
int16_t B[INNER * COLS];
int64_t C[ROWS * COLS];

#define SD_MAGIC          0x50554441u /* "PUDA" */
#define SD_BLOCK_HEADER   2048u
#define SD_BLOCK_MATRIX_A 2049u
#define SD_BLOCK_MATRIX_B 2050u
#define SD_BLOCK_MATRIX_C 2051u

typedef struct {
    uint32_t magic;
    uint32_t rows;
    uint32_t inner;
    uint32_t cols;
} sd_matrix_header_t;

_Static_assert(sizeof(A) <= SD_BLOCK_SIZE, "Matrix A must fit in one SD block");
_Static_assert(sizeof(B) <= SD_BLOCK_SIZE, "Matrix B must fit in one SD block");
_Static_assert(sizeof(C) <= SD_BLOCK_SIZE, "Matrix C must fit in one SD block");

static void led_init(void) {
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN, false);
}

static void led_set(bool on) {
    gpio_put(PICO_DEFAULT_LED_PIN, on);
}

static void blink_forever(uint32_t period_ms) {
    bool on = false;
    while (true) {
        on = !on;
        led_set(on);
        sleep_ms(period_ms);
    }
}

static bool sd_write_padded_block(uint32_t block_idx, const void *data, size_t len) {
    uint8_t buf[SD_BLOCK_SIZE];
    memset(buf, 0, sizeof(buf));
    memcpy(buf, data, len);
    return sd_card_write_block(block_idx, buf);
}

static bool sd_read_padded_block(uint32_t block_idx, void *data, size_t len) {
    uint8_t buf[SD_BLOCK_SIZE];
    if (!sd_card_read_block(block_idx, buf)) {
        return false;
    }
    memcpy(data, buf, len);
    return true;
}


int main(void) {
 
    stdio_init_all();
    led_init();

    sleep_ms(10000);

    printf("PUDA Master starting...\n");
    
    // Initialize Core 1.
    core1_init();
    
    // Initialize test matrices.
    for (uint32_t i = 0; i < ROWS * INNER; i++) {
        A[i] = 1;
    }

    for (uint32_t i = 0; i < INNER * COLS; i++) {
        B[i] = 1;
    }
    // Initialize the scheduler and worker communication.
    if (!scheduler_init()) {
        printf("ERROR: Scheduler initialization failed\n");
        blink_forever(100);
    }

    printf("Scheduler initialized\n");

    // Start matrix multiplication.
    // For now, matrix data is supplied from RAM.
    if (!scheduler_start(A, B, C, ROWS, INNER, COLS)) {
        printf("ERROR: Scheduler start failed\n");
        while (true) {}
    }

    printf("Scheduler started\n");

    while (!scheduler_is_complete()) {
       // printf("not complete\n");
        scheduler_run();
        
    }
    
    printf("Result:\n");

    for (uint32_t i = 0; i < ROWS; i++) {
        for (uint32_t j = 0; j < COLS; j++) {
            printf("%lld ", (long long)C[i * COLS + j]);
        }
        printf("\n");
    }
    printf("Matrix multiplication complete!\n");
    led_set(true);

    while (true) { }
}
