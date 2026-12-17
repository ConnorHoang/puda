#ifndef SD_CARD_H
#define SD_CARD_H

#include <stdbool.h>
#include <stdint.h>

#include "hardware/pio.h"

/*
 * Dedicated PIO and GPIO resources for SD card SPI.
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
 * Initialize the PIO SPI hardware and run the SD card initialization sequence
 * (CMD0 -> CMD8 -> ACMD41 -> CMD58), then switch the SPI clock to SD_RUN_BAUD_HZ.
 */
bool sd_card_init(void);

/**
 * Return true if the initialized card reported SDHC/SDXC block addressing
 * via OCR CCS (CMD58).
 */
bool sd_card_is_sdhc(void);

/**
 * Return the current effective PIO SPI clock frequency in Hz.
 */
uint32_t sd_card_get_baudrate(void);

/**
 * Blocking single-block read (CMD17) into dst[SD_BLOCK_SIZE].
 */
bool sd_card_read_block(uint32_t block_idx, uint8_t dst[SD_BLOCK_SIZE]);

/**
 * Blocking single-block write (CMD24) of src[SD_BLOCK_SIZE] at block_idx.
 */
bool sd_card_write_block(uint32_t block_idx, const uint8_t src[SD_BLOCK_SIZE]);

#endif
