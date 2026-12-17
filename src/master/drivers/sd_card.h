#ifndef SD_CARD_H
#define SD_CARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hardware/pio.h"

/*
 * Dedicated PIO, GPIO, and DMA resources for SD card SPI.
 * Isolated from nibble_bus (pio0/pio1, GPIO 0..5, 10..21).
 */
#define SD_SPI_PIO       pio2
#define SD_PIN_SCK       6u
#define SD_PIN_MOSI      7u
#define SD_PIN_MISO      8u
#define SD_PIN_CS        9u

#define SD_INIT_BAUD_HZ  400000u
#define SD_RUN_BAUD_HZ   25000000u
#define SD_BLOCK_SIZE    512u

/**
 * Initialize the PIO SPI hardware, claim dedicated DMA channels, and run the
 * SD card initialization sequence (CMD0 -> CMD8 -> ACMD41 -> CMD58), then
 * switch the SPI clock to SD_RUN_BAUD_HZ.
 *
 * Safe to call again if initialization previously failed.
 */
bool sd_card_init(void);

/**
 * Release the PIO state machine, PIO program, and DMA channels claimed by
 * sd_card_init().
 */
void sd_card_deinit(void);

/**
 * Return true if the initialized card reported SDHC/SDXC block addressing
 * via OCR CCS (CMD58).
 */
bool sd_card_is_sdhc(void);

/**
 * Return the current effective PIO SPI clock frequency in Hz.
 */
uint32_t sd_card_get_baudrate(void);

typedef void (*sd_read_callback_t)(bool ok, void *user_data);

/**
 * Start an interrupt/event-driven non-blocking single-block read (CMD17) into
 * dst[SD_BLOCK_SIZE] using PIO token-wait IRQ + paired RX/TX DMA IRQs.
 *
 * When the transfer finishes (or times out waiting for the 0xFE data token),
 * callback(ok, user_data) is invoked from IRQ context (keep it short; do not
 * call printf() inside the callback).
 *
 * block_idx is always a 512-byte logical block index; SDSC byte-address
 * scaling is handled internally.
 */
bool sd_card_read_block_async(
    uint32_t block_idx,
    uint8_t dst[SD_BLOCK_SIZE],
    sd_read_callback_t callback,
    void *user_data
);

/**
 * Start a non-blocking single-block read (CMD17) into dst[SD_BLOCK_SIZE]
 * without a completion callback (poll completion with sd_card_read_block_poll()).
 */
bool sd_card_read_block_start(uint32_t block_idx, uint8_t dst[SD_BLOCK_SIZE]);

/**
 * Return true once the active non-blocking block read has finished.
 * (All stage transitions are driven by PIO and DMA interrupts.)
 */
bool sd_card_read_block_poll(void);

/**
 * Single-block read convenience wrapper around sd_card_read_block_async() that
 * sleeps in __wfe() until the completion interrupt wakes the core.
 */
bool sd_card_read_block(uint32_t block_idx, uint8_t dst[SD_BLOCK_SIZE]);

/**
 * Blocking single-block write (CMD24) of src[SD_BLOCK_SIZE] at block_idx.
 */
bool sd_card_write_block(uint32_t block_idx, const uint8_t src[SD_BLOCK_SIZE]);

#endif
