#include <stdio.h>
#include <stdint.h>

#include "pico/stdlib.h"
#include "pico/multicore.h"

#include "scheduler.h"
#include "core1.h"

#define ROWS 2
#define INNER 64
#define COLS 2

int16_t A[ROWS * INNER];
int16_t B[INNER * COLS];
int64_t C[ROWS * COLS];


int main(void) {
 
    stdio_init_all();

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
        while (true) { }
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

//    for (uint32_t i = 0; i < ROWS; i++) {
//        for (uint32_t j = 0; j < COLS; j++) {
//            printf("%lld ", (long long)C[i * COLS + j]);
//        }
//        printf("\n");
//    }
//    printf("Matrix multiplication complete!\n");

    while (true) { printf("hi5"); sleep_ms(1000);}
}
