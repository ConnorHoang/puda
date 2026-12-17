#include <stdio.h>
#include "pico/stdlib.h"
#include "worker_bus.h"
#include "compute.h"

int main(void) {
    stdio_init_all();
    sleep_ms(10000);
    printf("Hello\n");
    if (!worker_bus_init()) {
        while (1) {
            tight_loop_contents();
        }
    }

    mac_block_t block;
    int64_t result;

    while (1) {
        // Wait for a job
        if (!worker_bus_wait_for_job(&block)) {
            continue;
        }

        // Computes
        result = compute_mac_block(&block);
        
        // Sends to master
        worker_bus_send_result(result);
    }

    return 0;
}
