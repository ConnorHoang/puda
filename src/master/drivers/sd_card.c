#include "drivers/sd_card.h"

#include <stdio.h>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include "sd_card.pio.h"

#define SD_TOKEN_POLLS        4000u
#define SD_ACMD41_ATTEMPTS    200
#define SD_WRITE_BUSY_POLLS   200000
#define SD_CMD_R1_POLLS       32
#define SD_PIO_CYCLES_PER_BIT 4.0f
#define SD_DATA_TOKEN         0xFEu

typedef enum {
    SD_DMA_STAGE_IDLE = 0,
    SD_DMA_STAGE_WAIT_TOKEN,
    SD_DMA_STAGE_PAYLOAD,
    SD_DMA_STAGE_CRC
} sd_dma_stage_t;

typedef struct {
    bool hw_ready;
    bool card_ready;
    bool is_sdhc;
    PIO pio;
    uint sm;
    uint offset;
    uint wait_token_offset;
    int tx_dma;
    int rx_dma;
    float clkdiv;
    uint32_t baud_hz;

    volatile bool done_flag;
    volatile bool read_ok;
    volatile bool dma_busy;
    volatile sd_dma_stage_t stage;
    uint8_t *rx_dst;
    sd_read_callback_t callback;
    void *callback_user_data;
} sd_card_ctx_t;

static const uint8_t g_sd_tx_ff = 0xFFu;
static uint8_t g_sd_crc_buf[2];

static sd_card_ctx_t g_sd = {
    .hw_ready = false,
    .card_ready = false,
    .is_sdhc = false,
    .pio = SD_SPI_PIO,
    .sm = 0u,
    .offset = 0u,
    .wait_token_offset = 0u,
    .tx_dma = -1,
    .rx_dma = -1,
    .clkdiv = 1.0f,
    .baud_hz = 0u,
    .done_flag = false,
    .read_ok = false,
    .dma_busy = false,
    .stage = SD_DMA_STAGE_IDLE,
    .rx_dst = NULL,
    .callback = NULL,
    .callback_user_data = NULL
};

static inline void cs_select(void) {
    asm volatile("nop \n nop \n nop");
    gpio_put(SD_PIN_CS, 0);
    asm volatile("nop \n nop \n nop");
}

static inline void cs_deselect(void) {
    asm volatile("nop \n nop \n nop");
    gpio_put(SD_PIN_CS, 1);
    asm volatile("nop \n nop \n nop");
}

static inline uint32_t sd_block_addr(uint32_t block_idx) {
    return g_sd.is_sdhc ? block_idx : (block_idx * SD_BLOCK_SIZE);
}

static void pio_spi_wait_idle(void) {
    while (!pio_sm_is_tx_fifo_empty(g_sd.pio, g_sd.sm) ||
           pio_sm_get_pc(g_sd.pio, g_sd.sm) != g_sd.offset) {
        tight_loop_contents();
    }
}

static void configure_sm_for_spi(bool enable) {
    pio_sm_set_enabled(g_sd.pio, g_sd.sm, false);

    pio_sm_config c = sd_spi_program_get_default_config(g_sd.offset);
    sm_config_set_sideset_pins(&c, SD_PIN_SCK);
    sm_config_set_out_pins(&c, SD_PIN_MOSI, 1);
    sm_config_set_in_pins(&c, SD_PIN_MISO);
    sm_config_set_out_shift(&c, false, true, 8);
    sm_config_set_in_shift(&c, false, true, 8);
    sm_config_set_clkdiv(&c, g_sd.clkdiv);

    pio_sm_init(g_sd.pio, g_sd.sm, g_sd.offset, &c);
    pio_sm_set_pins_with_mask(g_sd.pio, g_sd.sm, 1u << SD_PIN_MOSI,
                              (1u << SD_PIN_SCK) | (1u << SD_PIN_MOSI));
    pio_sm_set_pindirs_with_mask(g_sd.pio, g_sd.sm,
                                 (1u << SD_PIN_SCK) | (1u << SD_PIN_MOSI),
                                 (1u << SD_PIN_SCK) | (1u << SD_PIN_MOSI) | (1u << SD_PIN_MISO));
    pio_sm_clear_fifos(g_sd.pio, g_sd.sm);
    pio_sm_set_enabled(g_sd.pio, g_sd.sm, enable);
}

static void configure_sm_for_wait_token(void) {
    pio_sm_set_enabled(g_sd.pio, g_sd.sm, false);

    pio_sm_config c = sd_wait_token_program_get_default_config(g_sd.wait_token_offset);
    sm_config_set_sideset_pins(&c, SD_PIN_SCK);
    sm_config_set_set_pins(&c, SD_PIN_MOSI, 1);
    sm_config_set_in_pins(&c, SD_PIN_MISO);
    sm_config_set_in_shift(&c, false, false, 32);
    sm_config_set_clkdiv(&c, g_sd.clkdiv);

    pio_sm_init(g_sd.pio, g_sd.sm, g_sd.wait_token_offset, &c);
    pio_sm_set_pins_with_mask(g_sd.pio, g_sd.sm, 1u << SD_PIN_MOSI,
                              (1u << SD_PIN_SCK) | (1u << SD_PIN_MOSI));
    pio_sm_set_pindirs_with_mask(g_sd.pio, g_sd.sm,
                                 (1u << SD_PIN_SCK) | (1u << SD_PIN_MOSI),
                                 (1u << SD_PIN_SCK) | (1u << SD_PIN_MOSI) | (1u << SD_PIN_MISO));
    pio_sm_clear_fifos(g_sd.pio, g_sd.sm);
}

static uint32_t pio_spi_set_baudrate(uint32_t target_baud_hz) {
    uint32_t sys_hz = clock_get_hz(clk_sys);
    float div = (float)sys_hz / (SD_PIO_CYCLES_PER_BIT * (float)target_baud_hz);
    if (div < 1.0f) {
        div = 1.0f;
    } else if (div > 65535.0f) {
        div = 65535.0f;
    }

    pio_spi_wait_idle();
    pio_sm_set_enabled(g_sd.pio, g_sd.sm, false);
    pio_sm_set_clkdiv(g_sd.pio, g_sd.sm, div);
    pio_sm_clkdiv_restart(g_sd.pio, g_sd.sm);
    pio_sm_set_enabled(g_sd.pio, g_sd.sm, true);

    g_sd.clkdiv = div;
    g_sd.baud_hz = (uint32_t)((float)sys_hz / (SD_PIO_CYCLES_PER_BIT * div));
    return g_sd.baud_hz;
}

static uint8_t pio_spi_xfer(uint8_t tx) {
    // Autopull shifts MSB-first from bit 31; autopush places received byte in bits 7..0.
    pio_sm_put_blocking(g_sd.pio, g_sd.sm, (uint32_t)tx << 24);
    return (uint8_t)pio_sm_get_blocking(g_sd.pio, g_sd.sm);
}

static void pio_spi_write_blocking(const uint8_t *src, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        (void)pio_spi_xfer(src[i]);
    }
}

static void pio_spi_read_blocking(uint8_t tx_fill, uint8_t *dst, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        dst[i] = pio_spi_xfer(tx_fill);
    }
}

static void arm_rx_tx_dma(uint8_t *dst, size_t len, bool write_inc);

static void finish_async_read(bool ok) {
    sd_read_callback_t cb = g_sd.callback;
    void *user_data = g_sd.callback_user_data;

    g_sd.stage = SD_DMA_STAGE_IDLE;
    g_sd.read_ok = ok;
    g_sd.dma_busy = false;
    g_sd.done_flag = true;
    g_sd.rx_dst = NULL;
    g_sd.callback = NULL;
    g_sd.callback_user_data = NULL;

    if (cb != NULL) {
        cb(ok, user_data);
    }
    __sev();
}

static void __isr sd_pio_irq_handler(void) {
    bool matched = pio_interrupt_get(g_sd.pio, 0);

    pio_set_irq0_source_mask_enabled(
        g_sd.pio,
        (1u << pis_interrupt0) | (1u << pis_interrupt1),
        false
    );
    pio_interrupt_clear(g_sd.pio, 0);
    pio_interrupt_clear(g_sd.pio, 1);

    // Switch SM0 back to normal byte-oriented SPI mode before DMA or cleanup.
    configure_sm_for_spi(true);

    if (!matched || g_sd.stage != SD_DMA_STAGE_WAIT_TOKEN) {
        cs_deselect();
        (void)pio_spi_xfer(0xFFu);
        finish_async_read(false);
        return;
    }

    g_sd.stage = SD_DMA_STAGE_PAYLOAD;
    arm_rx_tx_dma(g_sd.rx_dst, SD_BLOCK_SIZE, true);
}

static void __isr sd_dma_irq_handler(void) {
    if (!dma_channel_get_irq0_status((uint)g_sd.rx_dma)) {
        return;
    }
    dma_channel_acknowledge_irq0((uint)g_sd.rx_dma);

    if (g_sd.stage == SD_DMA_STAGE_PAYLOAD) {
        g_sd.stage = SD_DMA_STAGE_CRC;
        arm_rx_tx_dma(g_sd_crc_buf, sizeof(g_sd_crc_buf), false);
        return;
    }

    if (g_sd.stage == SD_DMA_STAGE_CRC) {
        pio_spi_wait_idle();
        cs_deselect();
        (void)pio_spi_xfer(0xFFu);
        finish_async_read(true);
    }
}

static bool pio_spi_hw_init(void) {
    if (g_sd.hw_ready) {
        return true;
    }

    gpio_init(SD_PIN_CS);
    gpio_set_dir(SD_PIN_CS, GPIO_OUT);
    gpio_put(SD_PIN_CS, 1);

    if (!pio_can_add_program(g_sd.pio, &sd_spi_program)) {
        return false;
    }

    int sm = pio_claim_unused_sm(g_sd.pio, false);
    if (sm < 0) {
        return false;
    }

    int tx_dma = dma_claim_unused_channel(false);
    int rx_dma = dma_claim_unused_channel(false);
    if (tx_dma < 0 || rx_dma < 0) {
        if (tx_dma >= 0) {
            dma_channel_unclaim((uint)tx_dma);
        }
        if (rx_dma >= 0) {
            dma_channel_unclaim((uint)rx_dma);
        }
        pio_sm_unclaim(g_sd.pio, (uint)sm);
        return false;
    }

    uint offset = pio_add_program(g_sd.pio, &sd_spi_program);
    if (!pio_can_add_program(g_sd.pio, &sd_wait_token_program)) {
        pio_remove_program(g_sd.pio, &sd_spi_program, offset);
        dma_channel_unclaim((uint)tx_dma);
        dma_channel_unclaim((uint)rx_dma);
        pio_sm_unclaim(g_sd.pio, (uint)sm);
        return false;
    }
    uint wait_token_offset = pio_add_program(g_sd.pio, &sd_wait_token_program);

    pio_gpio_init(g_sd.pio, SD_PIN_SCK);
    pio_gpio_init(g_sd.pio, SD_PIN_MOSI);
    pio_gpio_init(g_sd.pio, SD_PIN_MISO);
    gpio_pull_up(SD_PIN_MISO);

    // Bypass the 2-cycle input synchronizer on MISO so high-speed sampling
    // matches the synchronous PIO SCK phase.
    pio_set_input_sync_bypass_with_mask(g_sd.pio, 1u << SD_PIN_MISO, 1u << SD_PIN_MISO);

    g_sd.sm = (uint)sm;
    g_sd.offset = offset;
    g_sd.wait_token_offset = wait_token_offset;
    g_sd.tx_dma = tx_dma;
    g_sd.rx_dma = rx_dma;
    g_sd.clkdiv = 1.0f;

    configure_sm_for_spi(true);
    g_sd.hw_ready = true;

    // Configure DMA IRQ 0 for RX completion (payload -> CRC -> done).
    dma_channel_acknowledge_irq0((uint)rx_dma);
    dma_channel_set_irq0_enabled((uint)rx_dma, true);
    irq_set_exclusive_handler(DMA_IRQ_0, sd_dma_irq_handler);
    irq_set_enabled(DMA_IRQ_0, true);

    // Configure PIO2 IRQ 0 for hardware 0xFE token matching / timeout.
    pio_set_irq0_source_mask_enabled(
        g_sd.pio,
        (1u << pis_interrupt0) | (1u << pis_interrupt1),
        false
    );
    pio_interrupt_clear(g_sd.pio, 0);
    pio_interrupt_clear(g_sd.pio, 1);
    int pio_irq = pio_get_irq_num(g_sd.pio, 0);
    irq_set_exclusive_handler((uint)pio_irq, sd_pio_irq_handler);
    irq_set_enabled((uint)pio_irq, true);

    pio_spi_set_baudrate(SD_INIT_BAUD_HZ);
    return true;
}

static uint8_t sd_wait_r1(int max_polls) {
    for (int i = 0; i < max_polls; ++i) {
        uint8_t r1 = pio_spi_xfer(0xFFu);
        if ((r1 & 0x80u) == 0u) {
            return r1;
        }
    }
    return 0xFFu;
}

static uint8_t sd_send_cmd(uint8_t cmd, uint32_t arg, uint8_t crc, int r1_polls) {
    uint8_t frame[6] = {
        (uint8_t)(0x40u | (cmd & 0x3Fu)),
        (uint8_t)(arg >> 24),
        (uint8_t)(arg >> 16),
        (uint8_t)(arg >> 8),
        (uint8_t)(arg & 0xFFu),
        crc
    };
    pio_spi_write_blocking(frame, sizeof(frame));
    return sd_wait_r1(r1_polls);
}

static bool sd_init_sequence(bool *is_sdhc) {
    *is_sdhc = false;

    cs_deselect();
    for (int i = 0; i < 12; ++i) {
        (void)pio_spi_xfer(0xFFu);
    }

    cs_select();
    uint8_t r1 = sd_send_cmd(0u, 0x00000000u, 0x95u, SD_CMD_R1_POLLS);
    cs_deselect();
    (void)pio_spi_xfer(0xFFu);
    if (r1 != 0x01u) {
        printf("SD init: CMD0 failed (r1=0x%02x)\n", r1);
        return false;
    }

    uint8_t r7[4] = {0};
    cs_select();
    r1 = sd_send_cmd(8u, 0x000001AAu, 0x87u, SD_CMD_R1_POLLS);
    if (r1 == 0x01u) {
        pio_spi_read_blocking(0xFFu, r7, sizeof(r7));
    }
    cs_deselect();
    (void)pio_spi_xfer(0xFFu);
    if (r1 != 0x01u || r7[2] != 0x01u || r7[3] != 0xAAu) {
        printf("SD init: CMD8 failed (r1=0x%02x, r7=%02x %02x %02x %02x)\n",
               r1, r7[0], r7[1], r7[2], r7[3]);
        return false;
    }

    bool ready = false;
    for (int attempt = 0; attempt < SD_ACMD41_ATTEMPTS; ++attempt) {
        cs_select();
        r1 = sd_send_cmd(55u, 0x00000000u, 0x65u, SD_CMD_R1_POLLS);
        cs_deselect();
        (void)pio_spi_xfer(0xFFu);

        if (r1 <= 0x01u) {
            cs_select();
            r1 = sd_send_cmd(41u, 0x40000000u, 0x77u, SD_CMD_R1_POLLS);
            cs_deselect();
            (void)pio_spi_xfer(0xFFu);
        }

        if (r1 == 0x00u) {
            ready = true;
            break;
        }
        sleep_ms(10);
    }
    if (!ready) {
        printf("SD init: ACMD41 timed out (last r1=0x%02x)\n", r1);
        return false;
    }

    uint8_t ocr[4] = {0};
    cs_select();
    r1 = sd_send_cmd(58u, 0x00000000u, 0xFDu, SD_CMD_R1_POLLS);
    if (r1 == 0x00u) {
        pio_spi_read_blocking(0xFFu, ocr, sizeof(ocr));
    }
    cs_deselect();
    (void)pio_spi_xfer(0xFFu);
    if (r1 != 0x00u) {
        printf("SD init: CMD58 failed (r1=0x%02x)\n", r1);
        return false;
    }

    *is_sdhc = ((ocr[0] & 0x40u) != 0u);
    return true;
}

static void arm_rx_tx_dma(uint8_t *dst, size_t len, bool write_inc) {
    dma_channel_config tx_cfg = dma_channel_get_default_config((uint)g_sd.tx_dma);
    channel_config_set_transfer_data_size(&tx_cfg, DMA_SIZE_8);
    channel_config_set_read_increment(&tx_cfg, false);
    channel_config_set_write_increment(&tx_cfg, false);
    channel_config_set_dreq(&tx_cfg, pio_get_dreq(g_sd.pio, g_sd.sm, true));

    dma_channel_config rx_cfg = dma_channel_get_default_config((uint)g_sd.rx_dma);
    channel_config_set_transfer_data_size(&rx_cfg, DMA_SIZE_8);
    channel_config_set_read_increment(&rx_cfg, false);
    channel_config_set_write_increment(&rx_cfg, write_inc);
    channel_config_set_dreq(&rx_cfg, pio_get_dreq(g_sd.pio, g_sd.sm, false));

    dma_channel_configure(
        (uint)g_sd.rx_dma,
        &rx_cfg,
        dst,
        &g_sd.pio->rxf[g_sd.sm],
        len,
        false
    );

    dma_channel_configure(
        (uint)g_sd.tx_dma,
        &tx_cfg,
        &g_sd.pio->txf[g_sd.sm],
        &g_sd_tx_ff,
        len,
        false
    );

    dma_start_channel_mask((1u << (uint)g_sd.rx_dma) | (1u << (uint)g_sd.tx_dma));
}

bool sd_card_init(void) {
    if (!pio_spi_hw_init()) {
        return false;
    }

    g_sd.card_ready = false;
    g_sd.done_flag = false;
    g_sd.dma_busy = false;
    g_sd.stage = SD_DMA_STAGE_IDLE;

    pio_spi_set_baudrate(SD_INIT_BAUD_HZ);

    bool is_sdhc = false;
    if (!sd_init_sequence(&is_sdhc)) {
        return false;
    }

    g_sd.is_sdhc = is_sdhc;
    pio_spi_set_baudrate(SD_RUN_BAUD_HZ);
    g_sd.card_ready = true;
    return true;
}

void sd_card_deinit(void) {
    if (!g_sd.hw_ready) {
        return;
    }

    if (g_sd.dma_busy) {
        pio_set_irq0_source_mask_enabled(
            g_sd.pio,
            (1u << pis_interrupt0) | (1u << pis_interrupt1),
            false
        );
        dma_channel_abort((uint)g_sd.rx_dma);
        dma_channel_abort((uint)g_sd.tx_dma);
        g_sd.dma_busy = false;
        g_sd.stage = SD_DMA_STAGE_IDLE;
    }

    int pio_irq = pio_get_irq_num(g_sd.pio, 0);
    irq_set_enabled((uint)pio_irq, false);
    irq_remove_handler((uint)pio_irq, sd_pio_irq_handler);

    dma_channel_set_irq0_enabled((uint)g_sd.rx_dma, false);
    irq_set_enabled(DMA_IRQ_0, false);
    irq_remove_handler(DMA_IRQ_0, sd_dma_irq_handler);

    cs_deselect();
    pio_sm_set_enabled(g_sd.pio, g_sd.sm, false);
    pio_remove_program(g_sd.pio, &sd_wait_token_program, g_sd.wait_token_offset);
    pio_remove_program(g_sd.pio, &sd_spi_program, g_sd.offset);
    pio_sm_unclaim(g_sd.pio, g_sd.sm);

    dma_channel_unclaim((uint)g_sd.tx_dma);
    dma_channel_unclaim((uint)g_sd.rx_dma);

    pio_set_input_sync_bypass_with_mask(g_sd.pio, 0u, 1u << SD_PIN_MISO);

    g_sd.tx_dma = -1;
    g_sd.rx_dma = -1;
    g_sd.hw_ready = false;
    g_sd.card_ready = false;
    g_sd.baud_hz = 0u;
}

bool sd_card_is_sdhc(void) {
    return g_sd.is_sdhc;
}

uint32_t sd_card_get_baudrate(void) {
    return g_sd.baud_hz;
}

bool sd_card_read_block_async(
    uint32_t block_idx,
    uint8_t dst[SD_BLOCK_SIZE],
    sd_read_callback_t callback,
    void *user_data
) {
    if (!g_sd.card_ready || g_sd.dma_busy || dst == NULL) {
        return false;
    }

    cs_select();
    uint8_t r1 = sd_send_cmd(17u, sd_block_addr(block_idx), 0xFFu, SD_CMD_R1_POLLS);
    if (r1 != 0x00u) {
        cs_deselect();
        (void)pio_spi_xfer(0xFFu);
        return false;
    }

    pio_spi_wait_idle();
    while (!pio_sm_is_rx_fifo_empty(g_sd.pio, g_sd.sm)) {
        (void)pio_sm_get(g_sd.pio, g_sd.sm);
    }

    g_sd.done_flag = false;
    g_sd.read_ok = false;
    g_sd.dma_busy = true;
    g_sd.stage = SD_DMA_STAGE_WAIT_TOKEN;
    g_sd.rx_dst = dst;
    g_sd.callback = callback;
    g_sd.callback_user_data = user_data;

    // Hand off 0xFE start-token waiting to PIO2; PIO IRQ 0 will start DMA.
    configure_sm_for_wait_token();
    pio_sm_put_blocking(g_sd.pio, g_sd.sm, SD_DATA_TOKEN);
    pio_sm_put_blocking(g_sd.pio, g_sd.sm, SD_TOKEN_POLLS - 1u);

    pio_interrupt_clear(g_sd.pio, 0);
    pio_interrupt_clear(g_sd.pio, 1);
    pio_set_irq0_source_mask_enabled(
        g_sd.pio,
        (1u << pis_interrupt0) | (1u << pis_interrupt1),
        true
    );
    pio_sm_set_enabled(g_sd.pio, g_sd.sm, true);

    return true;
}

bool sd_card_read_block_start(uint32_t block_idx, uint8_t dst[SD_BLOCK_SIZE]) {
    return sd_card_read_block_async(block_idx, dst, NULL, NULL);
}

bool sd_card_read_block_poll(void) {
    return !g_sd.dma_busy && g_sd.done_flag;
}

bool sd_card_read_block(uint32_t block_idx, uint8_t dst[SD_BLOCK_SIZE]) {
    if (!sd_card_read_block_async(block_idx, dst, NULL, NULL)) {
        return false;
    }
    while (g_sd.dma_busy) {
        __wfe();
    }
    return g_sd.read_ok;
}

bool sd_card_write_block(uint32_t block_idx, const uint8_t src[SD_BLOCK_SIZE]) {
    if (!g_sd.card_ready || g_sd.dma_busy || src == NULL) {
        return false;
    }

    cs_select();
    uint8_t r1 = sd_send_cmd(24u, sd_block_addr(block_idx), 0xFFu, SD_CMD_R1_POLLS);
    if (r1 != 0x00u) {
        cs_deselect();
        (void)pio_spi_xfer(0xFFu);
        return false;
    }

    (void)pio_spi_xfer(0xFFu);
    (void)pio_spi_xfer(0xFEu);
    pio_spi_write_blocking(src, SD_BLOCK_SIZE);
    (void)pio_spi_xfer(0xFFu);
    (void)pio_spi_xfer(0xFFu);

    uint8_t resp = pio_spi_xfer(0xFFu);
    if ((resp & 0x1Fu) != 0x05u) {
        cs_deselect();
        (void)pio_spi_xfer(0xFFu);
        return false;
    }

    for (int i = 0; i < SD_WRITE_BUSY_POLLS; ++i) {
        if (pio_spi_xfer(0xFFu) == 0xFFu) {
            cs_deselect();
            (void)pio_spi_xfer(0xFFu);
            return true;
        }
    }

    cs_deselect();
    (void)pio_spi_xfer(0xFFu);
    return false;
}
