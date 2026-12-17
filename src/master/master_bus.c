#include "master_bus.h"

#include <string.h>

#include "pico/stdlib.h"

#include "hardware/dma.h"
#include "hardware/pio.h"

#include "../common/bus_config.h"
#include "../common/nibble_bus.h"
#include "nibble_bus.pio.h"

typedef enum {
    MASTER_CHANNEL_IDLE,
    MASTER_CHANNEL_TX,
    MASTER_CHANNEL_RX
} master_channel_state_t;

typedef struct {
    PIO pio;

    uint clock_sm;
    uint data_sm;

    uint clock_offset;
    uint tx_offset;
    uint rx_offset;

    uint dma_channel;

    worker_pins_t pins;

    master_channel_state_t state;

    uint32_t tx_words[BLOCK_WORDS];
    uint32_t rx_words[RESULT_WORDS];

} master_channel_t;

static master_channel_t channels[NUM_WORKERS];

// PIO allocation:
//
// PIO0 SM0: Worker 1 clock
// PIO0 SM1: Worker 1 data
// PIO0 SM2: Worker 2 clock
// PIO0 SM3: Worker 2 data
//
// PIO1 SM0: Worker 3 clock
// PIO1 SM1: Worker 3 data

static const PIO worker_pio[] = { pio0, pio0, pio1 };

static const uint worker_clock_sm[] = { 0, 2, 0 };

static const uint worker_data_sm[] = { 1, 3, 1 };

static void configure_data_sm(
    master_channel_t *channel,
    bool transmit
) {
    PIO pio = channel->pio;
    uint sm = channel->data_sm;

    pio_sm_set_enabled(pio, sm, false);
    pio_sm_clear_fifos(pio, sm);
    pio_sm_restart(pio, sm);

    uint offset = transmit
        ? channel->tx_offset
        : channel->rx_offset;

    pio_sm_config config = transmit
        ? nibble_tx_program_get_default_config(offset)
        : nibble_rx_program_get_default_config(offset);

    // Configure the four-bit data bus.
    if (transmit) {
        sm_config_set_out_pins(
            &config,
            channel->pins.data_base,
            DATA_WIDTH
        );

        sm_config_set_out_shift(&config, true, true, 32);
    } else {
        sm_config_set_in_pins(
            &config,
            channel->pins.data_base
        );

        sm_config_set_in_shift(&config, true, true, 32);
    }

    // The clock is monitored using JMP_PIN.
    sm_config_set_jmp_pin(
        &config,
        channel->pins.clock_pin
    );

    sm_config_set_clkdiv(&config, 1.0f);

    pio_sm_init(pio, sm, offset, &config);

    pio_sm_set_consecutive_pindirs(
        pio,
        sm,
        channel->pins.data_base,
        DATA_WIDTH,
        transmit
    );
}

static void configure_clock_sm(
    master_channel_t *channel
) {
    PIO pio = channel->pio;
    uint sm = channel->clock_sm;

    pio_sm_set_enabled(pio, sm, false);
    pio_sm_clear_fifos(pio, sm);
    pio_sm_restart(pio, sm);

    pio_sm_config config =
        nibble_clock_program_get_default_config(
            channel->clock_offset
        );

    sm_config_set_set_pins(
        &config,
        channel->pins.clock_pin,
        1
    );

    sm_config_set_out_shift(&config, true, false, 32);
    sm_config_set_clkdiv(&config, 1.0f);

    pio_sm_init(
        pio,
        sm,
        channel->clock_offset,
        &config
    );

    pio_sm_set_consecutive_pindirs(
        pio,
        sm,
        channel->pins.clock_pin,
        1,
        true
    );

    // Clock starts low.
    pio_sm_set_pins_with_mask(
        pio,
        sm,
        0,
        1u << channel->pins.clock_pin
    );
}

static void start_clock(
    master_channel_t *channel,
    uint32_t nibble_count
) {
    // Clock program also receives count minus one.
    pio_sm_put_blocking(
        channel->pio,
        channel->clock_sm,
        nibble_count - 1
    );

    // Give the data SM time to reach its first clock wait.
    sleep_us(2);

    pio_sm_set_enabled(
        channel->pio,
        channel->clock_sm,
        true
    );
}

static void configure_tx_dma(
    master_channel_t *channel,
    const uint32_t *words,
    uint32_t word_count
) {
    dma_channel_config config =
        dma_channel_get_default_config(channel->dma_channel);

    channel_config_set_transfer_data_size(&config, DMA_SIZE_32);
    channel_config_set_read_increment(&config, true);
    channel_config_set_write_increment(&config, false);

    channel_config_set_dreq(
        &config,
        pio_get_dreq(
            channel->pio,
            channel->data_sm,
            true
        )
    );

    dma_channel_configure(
        channel->dma_channel,
        &config,
        &channel->pio->txf[channel->data_sm],
        words,
        word_count,
        false
    );
}

static void configure_rx_dma(
    master_channel_t *channel,
    uint32_t *words,
    uint32_t word_count
) {
    dma_channel_config config =
        dma_channel_get_default_config(channel->dma_channel);

    channel_config_set_transfer_data_size(&config, DMA_SIZE_32);
    channel_config_set_read_increment(&config, false);
    channel_config_set_write_increment(&config, true);

    channel_config_set_dreq(
        &config,
        pio_get_dreq(
            channel->pio,
            channel->data_sm,
            false
        )
    );

    dma_channel_configure(
        channel->dma_channel,
        &config,
        words,
        &channel->pio->rxf[channel->data_sm],
        word_count,
        false
    );
}

bool master_bus_init(void) {
    uint tx_offset[2];
    uint rx_offset[2];
    uint clock_offset[2];

    // Load the shared PIO programs once per used PIO block.
    uint pio_count = (NUM_WORKERS > 2) ? 2 : 1;
    for (uint i = 0; i < pio_count; i++) {
        PIO pio = i == 0 ? pio0 : pio1;

        tx_offset[i] = pio_add_program(
            pio,
            &nibble_tx_program
        );

        rx_offset[i] = pio_add_program(
            pio,
            &nibble_rx_program
        );

        clock_offset[i] = pio_add_program(
            pio,
            &nibble_clock_program
        );
    }

    for (uint i = 0; i < NUM_WORKERS; i++) {
        master_channel_t *channel = &channels[i];

        channel->pio = worker_pio[i];
        channel->clock_sm = worker_clock_sm[i];
        channel->data_sm = worker_data_sm[i];
        channel->pins = worker_pins[i];

        uint pio_index = channel->pio == pio0 ? 0 : 1;

        channel->tx_offset = tx_offset[pio_index];
        channel->rx_offset = rx_offset[pio_index];
        channel->clock_offset = clock_offset[pio_index];

        channel->state = MASTER_CHANNEL_IDLE;

        // Claim the state machines.
        pio_sm_claim(channel->pio, channel->clock_sm);
        pio_sm_claim(channel->pio, channel->data_sm);

        // Initialize the PIO GPIO connections.
        for (uint pin = 0; pin < DATA_WIDTH; pin++) {
            pio_gpio_init(
                channel->pio,
                channel->pins.data_base + pin
            );
        }

        pio_gpio_init(
            channel->pio,
            channel->pins.clock_pin
        );
        gpio_pull_down(channel->pins.clock_pin);

        // READY is driven by the worker.
        gpio_init(channel->pins.ready_pin);
        gpio_set_dir(channel->pins.ready_pin, GPIO_IN);
        gpio_pull_down(channel->pins.ready_pin);

        // One DMA channel per worker.
        channel->dma_channel = dma_claim_unused_channel(true);

        // Drive CLOCK low at idle before any worker transfer starts.
        configure_clock_sm(channel);
    }

    return true;
}

bool master_bus_worker_ready(uint8_t worker_id) {
    if (worker_id >= NUM_WORKERS) {
        return false;
    }

    return gpio_get(channels[worker_id].pins.ready_pin);
}

bool master_bus_start_send(
    uint8_t worker_id,
    const mac_block_t *block
) {
    if (worker_id >= NUM_WORKERS || block == NULL) {
        return false;
    }

    master_channel_t *channel = &channels[worker_id];

    if (channel->state != MASTER_CHANNEL_IDLE) {
        return false;
    }

    if (!master_bus_worker_ready(worker_id)) {
        return false;
    }

    nibble_pack_block(block, channel->tx_words);

    configure_data_sm(channel, true);
    configure_clock_sm(channel);

    // The data SM first consumes its nibble count.
    pio_sm_put_blocking(
        channel->pio,
        channel->data_sm,
        BLOCK_NIBBLES - 1
    );

    configure_tx_dma(
        channel,
        channel->tx_words,
        BLOCK_WORDS
    );

    // Start DMA before enabling the data SM.
    dma_start_channel_mask(1u << channel->dma_channel);

    pio_sm_set_enabled(
        channel->pio,
        channel->data_sm,
        true
    );

    start_clock(channel, BLOCK_NIBBLES);

    channel->state = MASTER_CHANNEL_TX;

    return true;
}

bool master_bus_start_receive(uint8_t worker_id) {
    if (worker_id >= NUM_WORKERS) {
        return false;
    }

    master_channel_t *channel = &channels[worker_id];

    if (channel->state != MASTER_CHANNEL_IDLE) {
        return false;
    }

    if (!master_bus_worker_ready(worker_id)) {
        return false;
    }

    configure_data_sm(channel, false);
    configure_clock_sm(channel);

    pio_sm_put_blocking(
        channel->pio,
        channel->data_sm,
        RESULT_NIBBLES - 1
    );

    configure_rx_dma(
        channel,
        channel->rx_words,
        RESULT_WORDS
    );

    dma_start_channel_mask(1u << channel->dma_channel);

    pio_sm_set_enabled(
        channel->pio,
        channel->data_sm,
        true
    );

    start_clock(channel, RESULT_NIBBLES);

    channel->state = MASTER_CHANNEL_RX;

    return true;
}

bool master_bus_is_done(uint8_t worker_id) {
    if (worker_id >= NUM_WORKERS) {
        return false;
    }

    master_channel_t *channel = &channels[worker_id];

    if (channel->state == MASTER_CHANNEL_IDLE) {
        return false;
    }

    if (dma_channel_is_busy(channel->dma_channel)) {
        return false;
    }

    // Both PIO programs return to their wrap target after
    // the final nibble/pulse. They then wait for another count.
    bool data_done =
        pio_sm_get_pc(channel->pio, channel->data_sm)
        == (channel->state == MASTER_CHANNEL_TX
            ? channel->tx_offset
            : channel->rx_offset);

    bool clock_done =
        pio_sm_get_pc(channel->pio, channel->clock_sm)
        == channel->clock_offset;

    return data_done && clock_done;
}

bool master_bus_get_result(
    uint8_t worker_id,
    int64_t *result
) {
    if (worker_id >= NUM_WORKERS || result == NULL) {
        return false;
    }

    master_channel_t *channel = &channels[worker_id];

    if (channel->state != MASTER_CHANNEL_RX) {
        return false;
    }

    if (!master_bus_is_done(worker_id)) {
        return false;
    }

    *result = nibble_unpack_result(channel->rx_words);

    return true;
}

void master_bus_release(uint8_t worker_id) {
    if (worker_id >= NUM_WORKERS) {
        return;
    }

    master_channel_t *channel = &channels[worker_id];

    pio_sm_set_enabled(
        channel->pio,
        channel->data_sm,
        false
    );

    pio_sm_set_enabled(
        channel->pio,
        channel->clock_sm,
        false
    );

    pio_sm_clear_fifos(channel->pio, channel->data_sm);
    pio_sm_clear_fifos(channel->pio, channel->clock_sm);

    channel->state = MASTER_CHANNEL_IDLE;
}
