#include <stdio.h>
#include "pico/stdlib.h"
#include "bus_config.h"
#include "worker_bus.h"
#include "compute.h"
#include "core1.h"

int main(void) {
    stdio_init_all();
    core1_init();
    sleep_ms(10000);
    printf("Hello\n");

    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN, false);

    if (!worker_bus_init()) {
        while (1) {
            gpio_put(PICO_DEFAULT_LED_PIN, true);
            sleep_ms(100);
            gpio_put(PICO_DEFAULT_LED_PIN, false);
            sleep_ms(100);
        }
    }

    bool led_state = true;
    gpio_put(PICO_DEFAULT_LED_PIN, led_state);

    printf("PUDA Worker ready (DATA=GPIO%d..%d, CLK=GPIO%d, READY=GPIO%d)\n",
           WORKER_DATA_BASE, WORKER_DATA_BASE + DATA_WIDTH - 1,
           WORKER_CLOCK, WORKER_READY);

    mac_block_t block;
    int64_t result;
    uint32_t job_count = 0;

    while (1) {
        // Wait for a job
        if (!worker_bus_wait_for_job(&block)) {
            continue;
        }

        // Compute
        result = compute_mac_block(&block);

        // Send to master
        if (worker_bus_send_result(result)) {
            job_count++;
            led_state = !led_state;
            gpio_put(PICO_DEFAULT_LED_PIN, led_state);
            printf("Worker: finished job #%lu, result=%lld\n",
                   (unsigned long)job_count, (long long)result);
        }
    }

    return 0;
}