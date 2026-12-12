#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"
// #include "hardware/spi.h"
// #include "hardware/i2c.h"
#include "drivers/nibble_rx.c"
#include "hardware/dma.h"
#include "hardware/pio.h"

// #include "hardware/timer.h"
// #include "hardware/watchdog.h"
// #include "hardware/clocks.h"
// #include "hardware/uart.h"
// #include "blink.pio.h"

#define BLOCK_LEN 64 // pairs of vals

#define DATA_BASE 10
#define CLOCK 14
#define READY 15
#define NIBBS_LENGTH (BLOCK_LEN * 2 * 4)   // nibbs per block, 2 x 16 bit vals
#define WORDS_PER_BLOCK (NIBBS_LENGTH / 8) // how data is recieved?

static uint32_t raw[WORDS_PER_BLOCK];

typedef struct {
  int16_t a[BLOCK_LEN];
  int16_t b[BLOCK_LEN];
} mac_block_t;

// void blink_pin_forever(PIO pio, uint sm, uint offset, uint pin, uint freq) {
//     blink_program_init(pio, sm, offset, pin);
//     pio_sm_set_enabled(pio, sm, true);

//     printf("Blinking pin %d at %d Hz\n", pin, freq);

//     // PIO counter program takes 3 more cycles in total than we pass as
//     // input (wait for n + 1; mov; jmp)
//     pio->txf[sm] = (125000000 / (2 * freq)) - 3;
// }

static void wait_for_rising_edge(void) {
  while (gpio_get(CLOCK)) {
    tight_loop_contents();
  }
  while (!gpio_get(CLOCK)) {
    tight_loop_contents();
  }
}

static void release_data_bus(void) {
  for (uint pin = DATA_BASE; pin < DATA_BASE + 4; pin++) {
    gpio_set_dir(pin, GPIO_IN);
  }
}

static uint8_t read_nibb(void) {
  uint8_t value = 0;

  for (uint bit = 0; bit < 4; bit++) {
    value |= (uint8_t)(gpio_get(DATA_BASE + bit) << bit);
  }

  return value;
}

static uint16_t receive_u16(void) {
  uint16_t value = 0;

  for (int i = 0; i < 4; i++) {
    wait_for_rising_edge();
    value = (uint16_t)((value << 4) | read_nibb());
  }

  return value;
}

static void write_nibb(uint8_t value) {
  for (uint bit = 0; bit < 4; bit++) {
    gpio_put(DATA_BASE + bit, (value >> bit) & 1u);
    gpio_set_dir(DATA_BASE + bit, GPIO_OUT);
  }
}
static void receive_block(mac_block_t *block) {
  for (int i = 0; i < BLOCK_LEN; i++) {
    uint16_t raw_a = receive_u16();
    uint16_t raw_b = receive_u16();

    memcpy(&block->a[i], &raw_a, sizeof(raw_a));
    memcpy(&block->b[i], &raw_b, sizeof(raw_b));
  }
}

static void configure_pio(PIO pio, uint sm, uint offset) {
  pio_gpio_init(pio, CLOCK);

  for (uint pin = DATA_BASE; pin < DATA_BASE + 4; pin++) {
    pio_gpio_init(pio, pin);
  }

  pio_sm_config config = nibble_rx_program_get_default_config(offset);

  sm_config_set_in_pins(&config, DATA_BASE);

  sm_config_set_in_shift(&config, false, true, 32);

  sm_config_set_clkdiv(&config, 1.0f);

  pio_sm_init(pio, sm, offset, &config);
  pio_sm_set_enabled(pio, sm, false);
}
static void configure_tx_pio(PIO pio, uint sm, uint offset) {
  pio_sm_config config = nibble_tx_program_get_default_config(offset);

  sm_config_set_out_pins(&config, DATA_BASE, 4);
  sm_config_set_out_shift(&config, true, true, 32);

  for (uint pin = DATA_BASE; pin < DATA_BASE + 4; pin++) {
    pio_gpio_init(pio, pin);
  }
  pio_sm_set_consecutive_pindirs(pio, sm, DATA_BASE, 4, false);

  pio_sm_init(pio, sm, offset, &config);
  pio_sm_set_enabled(pio, sm, false);
}

static void send_u64_pio(PIO pio, uint sm, uint64_t value) {
  // Pack nibbles so the PIO sends them msb first
  uint32_t words[2] = {0, 0};

  for (unsigned i = 0; i < 16; i++) {
    unsigned shift = 60 - 4 * i;
    uint32_t nibble = (uint32_t)((value >> shift) & 0x0Fu);
    words[i / 8] |= nibble << (4 * (i % 8));
  }

  pio_interrupt_clear(pio, 0);
  pio_sm_set_consecutive_pindirs(pio, sm, DATA_BASE, 4, true);

  pio_sm_set_enabled(pio, sm, true);

  pio_sm_put_blocking(pio, sm, words[0]);
  pio_sm_put_blocking(pio, sm, words[1]);

  while (!pio_interrupt_get(pio, 0)) {
    tight_loop_contents();
  }

  pio_sm_set_enabled(pio, sm, false);

  pio_sm_set_consecutive_pindirs(pio, sm, DATA_BASE, 4, false);
}

static void receive_block_pio_dma(PIO pio, uint sm, int dma_channel,
                                  mac_block_t *block) {
  pio_sm_set_enabled(pio, sm, false);
  pio_sm_clear_fifos(pio, sm);
  pio_sm_restart(pio, sm);

  dma_channel_config dma_config = dma_channel_get_default_config(dma_channel);
  channel_config_set_transfer_data_size(&dma_config, DMA_SIZE_32);
  channel_config_set_read_increment(&dma_config, false);
  channel_config_set_write_increment(&dma_config, true);
  channel_config_set_dreq(&dma_config, pio_get_dreq(pio, sm, false));

  dma_channel_configure(dma_channel, &dma_config,
                        raw,           // dest in RAM
                        &pio->rxf[sm], // PIO RX FIFO
                        WORDS_PER_BLOCK, false);

  // arm the receiver.
  pio_sm_set_enabled(pio, sm, true);
  dma_start_channel_mask(1u << dma_channel);
  gpio_put(READY, 1);

  dma_channel_wait_for_finish_blocking(dma_channel);
  gpio_put(READY, 0);

  // convert to signed 16-bit
  uint16_t value = 0;
  unsigned nibble_in_value = 0;
  unsigned value_index = 0;

  for (unsigned i = 0; i < NIBBS_LENGTH; i++) {
    unsigned word_index = i / 8;
    unsigned nibble_index = i % 8;
    unsigned shift = 28 - 4 * nibble_index;

    uint16_t nibble = (uint16_t)((raw[word_index] >> shift) & 0x0Fu);
    value = (uint16_t)((value << 4) | nibble);

    if (++nibble_in_value == 4) {
      int16_t signed_value;
      memcpy(&signed_value, &value, sizeof(signed_value));

      if ((value_index & 1u) == 0) {
        block->a[value_index / 2] = signed_value;
      } else {
        block->b[value_index / 2] = signed_value;
      }

      ++value_index;
      nibble_in_value = 0;
      value = 0;
    }
  }

  pio_sm_set_enabled(pio, sm, false);
}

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
