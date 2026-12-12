#include <stdint.h>
#include <stdio.h>

#include "pico/stdlib.h"
#include "hardware/dma.h"
#include "drivers/nibble_rx.h"

static int64_t calculate_block(const mac_block_t *block) {
  int64_t sum = 0;

  for (int i = 0; i < BLOCK_LEN; i++) {
    sum += (int32_t)block->a[i] * (int32_t)block->b[i];
  }

  return sum;
}

int main() {
  stdio_init_all();
  for (uint pin = DATA_BASE; pin < DATA_BASE + 4; pin++) {
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_IN);
  }

  gpio_init(CLOCK);
  gpio_set_dir(CLOCK, GPIO_IN);

  gpio_init(READY);
  gpio_put(READY, 0);
  gpio_set_dir(READY, GPIO_OUT);

  PIO pio = pio0;
  uint rx_sm = pio_claim_unused_sm(pio, true);
  uint offset = pio_add_program(pio, &nibble_rx_program);
  int dma_channel = dma_claim_unused_channel(true);
  configure_pio(pio, rx_sm, offset);

  uint tx_sm = pio_claim_unused_sm(pio, true);
  uint tx_offset = pio_add_program(pio, &nibble_tx_program);
  configure_tx_pio(pio, tx_sm, tx_offset);

  mac_block_t block;

  while (true) {
    //         printf("Hello, world!\n");
    //         sleep_ms(1000);
    // uint16_t recieved = 0;
    // gpio_put(READY, 1);
    // receive_block(&block);
    // gpio_put(READY, 0);
    receive_block_pio_dma(pio, rx_sm, dma_channel, &block);

    int64_t partial_sum = calculate_block(&block);
    send_u64_pio(pio, tx_sm, (uint64_t)partial_sum);

    // for (int i = 0; i < NIBBS_LENGTH; i++) {
    //     wait_for_rising_edge();
    //     recieved = (uint16_t)((recieved << 4) | read_nibb());
    // }
    // gpio_put(READY, 0);
    // release_data_bus();

    // sleep_us(2);

    // for (int i = NIBBS_LENGTH - 1; i >= 0; --i) {
    //     uint8_t nibble = (recieved >> (i * 4)) & 0x0Fu;
    //     write_nibb(nibble);
    //     wait_for_rising_edge();
    // }

    // release_data_bus();
    // sleep_us(2);
  }
}
// }
