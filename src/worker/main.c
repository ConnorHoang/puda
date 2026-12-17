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

#ifdef PICO_DEFAULT_LED_PIN
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN, false);
#endif

    if (!worker_bus_init()) {
        while (1) {
#ifdef PICO_DEFAULT_LED_PIN
            gpio_put(PICO_DEFAULT_LED_PIN, true);
            sleep_ms(100);
            gpio_put(PICO_DEFAULT_LED_PIN, false);
            sleep_ms(100);
#else
            tight_loop_contents();
#endif
        }
    }

#ifdef PICO_DEFAULT_LED_PIN
    bool led_state = true;
    gpio_put(PICO_DEFAULT_LED_PIN, led_state);
#endif

    printf("PUDA Worker ready (DATA=GPIO%d..%d, CLK=GPIO%d, READY=GPIO%d)\n",
           WORKER_DATA_BASE, WORKER_DATA_BASE + DATA_WIDTH - 1,
           WORKER_CLOCK, WORKER_READY);

    mac_block_t block;
    int64_t result;
    uint32_t job_count = 0;

    while (1) {
        // Wait for a job from the master
        if (!worker_bus_wait_for_job(&block)) {
            continue;
        }

        // Compute the partial dot product
        result = compute_mac_block(&block);

        // Send the result back to the master
        if (worker_bus_send_result(result)) {
            job_count++;
#ifdef PICO_DEFAULT_LED_PIN
            led_state = !led_state;
            gpio_put(PICO_DEFAULT_LED_PIN, led_state);
#endif
            printf("Worker: finished job #%lu, result=%lld\n",
                   (unsigned long)job_count, (long long)result);
        }
    }

    return 0;
}
