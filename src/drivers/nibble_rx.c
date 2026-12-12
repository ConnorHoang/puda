#include <string.h>

#include "drivers/nibble_rx.h"
#include "hardware/dma.h"

static uint32_t raw[WORDS_PER_BLOCK];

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

void configure_pio(PIO pio, uint sm, uint offset) {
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
void configure_tx_pio(PIO pio, uint sm, uint offset) {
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

void send_u64_pio(PIO pio, uint sm, uint64_t value) {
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

void receive_block_pio_dma(PIO pio, uint sm, int dma_channel,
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
