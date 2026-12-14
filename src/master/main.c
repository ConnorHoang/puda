#include <stdint.h>
#include <stdio.h>

#include "core1.h"
#include "drivers/nibble_rx.h"
#include "hardware/dma.h"
#include "pico/stdlib.h"
#include "schduler.h"
#include "shared_queue.h"


//    typedef struct {
//      const mac_block_t *block;
//      int start, end; // bounds of MAC
//    } mac_range_t;
//    
//    static int64_t mac_range(const void *arg) {
//      const mac_range_t *range = arg;
//      int64_t sum = 0;
//      for (int i = range->start; i < range->end; i++) {
//        sum +=
//            (int32_t)range->block->a[i] *
//            (int32_t)
//                range->block->b[i]; // only calculate over bounded range, boundery
//                                    // is where split occurs between cores
//      }
//      return sum;
//    }
//    
//    // split job and execute across 2 cores
//    static int64_t calculate_block(const mac_block_t *block) {
//      mac_range_t split0 = {block, 0, BLOCK_LEN / 2};
//      mac_range_t split1 = {block, BLOCK_LEN / 2, BLOCK_LEN};
//      core1_submit(mac_range, &split1);
//      int64_t sum0 = mac_range(&split0);
//    
//      int64_t sum1;
//      while (!core1_collect(&sum1, 10)) {
//      }
//      return sum0 + sum1;
//    }
//    
//    int main() {
//      stdio_init_all();
//      core1_init();
//      for (uint pin = DATA_BASE; pin < DATA_BASE + 4; pin++) {
//        gpio_init(pin);
//        gpio_set_dir(pin, GPIO_IN);
//      }
//    
//      gpio_init(CLOCK);
//      gpio_set_dir(CLOCK, GPIO_IN);
//    
//      gpio_init(READY);
//      gpio_put(READY, 0);
//      gpio_set_dir(READY, GPIO_OUT);
//    
//      PIO pio = pio0;
//      uint rx_sm = pio_claim_unused_sm(pio, true);
//      uint offset = pio_add_program(pio, &nibble_rx_program);
//      int dma_channel = dma_claim_unused_channel(true);
//      configure_pio(pio, rx_sm, offset);
//    
//      uint tx_sm = pio_claim_unused_sm(pio, true);
//      uint tx_offset = pio_add_program(pio, &nibble_tx_program);
//      configure_tx_pio(pio, tx_sm, tx_offset);
//    
//      mac_block_t block;
//    
//      while (true) {
//        // receive_block_pio_dma(pio, rx_sm, dma_channel, &block);
//    
//        int64_t result = calculate_block(&block);
//    
//        // send_u64_pio(pio, tx_sm, (uint64_t)result);
//      }
//    }
//    // }
int main(void) {
    stdio_init_all();
    scheduler_init();
    
    mac_block_t block;
    //in real life submit each tile as it becomes available, request from sd card
    for (int i = 0; i < BLOCK_LEN; i++) {
        block.a[i] = i+1;
        block.b[i] = 2;
    }

    while (true) {
        scheduler_submit(&block);
        scheduler_run();
        worker_result_t resultl
        
        while (scheduler_get_result(&result)) {
            printf("Job %lu result: %lld\n", (unsigned long) result.job_id, (long long)result.result); 
        }
    }
} 
        }
    }
}
