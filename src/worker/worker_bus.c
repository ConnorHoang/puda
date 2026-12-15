#include "worker_bus.h"

#include "pico/stdlib.h"

#include "hardware/dma.h"
#include "hardware/pio.h"

#include "../common/bus_config.h"
#include "../common/nibble_bus.h"
#include "nibble_bus.pio.h"
#include <stdio.h>



#define WORKER_PIO pio0
#define WORKER_DATA_SM 0

static uint tx_offset;
static uint rx_offset;

static uint dma_channel;

static uint32_t tx_words[RESULT_WORDS];
static uint32_t rx_words[BLOCK_WORDS];

static bool initialized = false;

static void configure_data_sm(bool transmit) {
    pio_sm_set_enabled(
        WORKER_PIO,
        WORKER_DATA_SM,
        false
    );

    pio_sm_clear_fifos(WORKER_PIO, WORKER_DATA_SM);
    pio_sm_restart(WORKER_PIO, WORKER_DATA_SM);

    uint offset = transmit ? tx_offset : rx_offset;

    pio_sm_config config = transmit
        ? nibble_tx_program_get_default_config(offset)
        : nibble_rx_program_get_default_config(offset);

    if (transmit) {
        sm_config_set_out_pins(
            &config,
            WORKER_DATA_BASE,
            DATA_WIDTH
        );

        sm_config_set_out_shift(&config, true, true, 32);
    } else {
        sm_config_set_in_pins(
            &config,
            WORKER_DATA_BASE
        );

        sm_config_set_in_shift(&config, true, true, 32);
    }

    // The worker watches its master-provided clock.
    sm_config_set_jmp_pin(&config, WORKER_CLOCK);
    sm_config_set_clkdiv(&config, 1.0f);

    pio_sm_init(
        WORKER_PIO,
        WORKER_DATA_SM,
        offset,
        &config
    );

    pio_sm_set_consecutive_pindirs(
        WORKER_PIO,
        WORKER_DATA_SM,
        WORKER_DATA_BASE,
        DATA_WIDTH,
        transmit
    );
}

static void configure_tx_dma(
    const uint32_t *words,
    uint32_t word_count
) {
    dma_channel_config config =
        dma_channel_get_default_config(dma_channel);

    channel_config_set_transfer_data_size(&config, DMA_SIZE_32);
    channel_config_set_read_increment(&config, true);
    channel_config_set_write_increment(&config, false);

    channel_config_set_dreq(
        &config,
        pio_get_dreq(WORKER_PIO, WORKER_DATA_SM, true)
    );

    dma_channel_configure(
        dma_channel,
        &config,
        &WORKER_PIO->txf[WORKER_DATA_SM],
        words,
        word_count,
        false
    );
}

static void configure_rx_dma(
    uint32_t *words,
    uint32_t word_count
) {
    dma_channel_config config =
        dma_channel_get_default_config(dma_channel);

    channel_config_set_transfer_data_size(&config, DMA_SIZE_32);
    channel_config_set_read_increment(&config, false);
    channel_config_set_write_increment(&config, true);

    channel_config_set_dreq(
        &config,
        pio_get_dreq(WORKER_PIO, WORKER_DATA_SM, false)
    );

    dma_channel_configure(
        dma_channel,
        &config,
        words,
        &WORKER_PIO->rxf[WORKER_DATA_SM],
        word_count,
        false
    );
}

bool worker_bus_init(void) {
    tx_offset = pio_add_program(
        WORKER_PIO,
        &nibble_tx_program
    );

    rx_offset = pio_add_program(
        WORKER_PIO,
        &nibble_rx_program
    );

    pio_sm_claim(WORKER_PIO, WORKER_DATA_SM);

    // Configure data GPIOs.
    for (uint pin = 0; pin < DATA_WIDTH; pin++) {
        pio_gpio_init(
            WORKER_PIO,
            WORKER_DATA_BASE + pin
        );
    }

    // Clock is an input from the master.
    pio_gpio_init(WORKER_PIO, WORKER_CLOCK);

    // READY is controlled by the worker's CPU.
    gpio_init(WORKER_READY);
    gpio_set_dir(WORKER_READY, GPIO_OUT);
    gpio_put(WORKER_READY, false);

    dma_channel = dma_claim_unused_channel(true);

    initialized = true;

    return true;
}

bool worker_bus_wait_for_job(mac_block_t *block) {
    if (!initialized || block == NULL) {
        return false;
    }

    configure_data_sm(false);

    // Worker expects a full matrix block.
    pio_sm_put_blocking(
        WORKER_PIO,
        WORKER_DATA_SM,
        BLOCK_NIBBLES - 1
    );

    configure_rx_dma(rx_words, BLOCK_WORDS);

    dma_start_channel_mask(1u << dma_channel);

    // Arm RX before telling the master we are ready.
    pio_sm_set_enabled(
        WORKER_PIO,
        WORKER_DATA_SM,
        true
    );

    gpio_put(WORKER_READY, true);
    printf("Worker: RX armed, asserting READY\n");
    printf("READY output: %d\n", gpio_get(WORKER_READY));

//    while(true) {sleep_ms(1000);}
    // Wait for the DMA transfer to finish.
    dma_channel_wait_for_finish_blocking(dma_channel);
    
    printf("DMA finished!\n");

    for (int i = 0; i < 10; i++) {
        printf("rx_words[%d] = 0x%08lx\n",
               i,
               (unsigned long)rx_words[i]);
    }

    // Wait for the PIO program to return to its initial pull.
    while (
        pio_sm_get_pc(WORKER_PIO, WORKER_DATA_SM) != rx_offset
    ) {
        tight_loop_contents();
    }

    gpio_put(WORKER_READY, false);

    pio_sm_set_enabled(
        WORKER_PIO,
        WORKER_DATA_SM,
        false
    );

    nibble_unpack_block(rx_words, block);

    return true;
}

bool worker_bus_send_result(int64_t result) {
    if (!initialized) {
        return false;
    }

    nibble_pack_result(result, tx_words);

    configure_data_sm(true);

    pio_sm_put_blocking(
        WORKER_PIO,
        WORKER_DATA_SM,
        RESULT_NIBBLES - 1
    );

    configure_tx_dma(tx_words, RESULT_WORDS);

    dma_start_channel_mask(1u << dma_channel);

    pio_sm_set_enabled(
        WORKER_PIO,
        WORKER_DATA_SM,
        true
    );

    //Signals to master we have a result ready.
    gpio_put(WORKER_READY, true);

    dma_channel_wait_for_finish_blocking(dma_channel);

    while (
        pio_sm_get_pc(WORKER_PIO, WORKER_DATA_SM) != tx_offset
    ) {
        
    }

    gpio_put(WORKER_READY, false);

    pio_sm_set_enabled(
        WORKER_PIO,
        WORKER_DATA_SM,
        false
    );

    return true;
}
