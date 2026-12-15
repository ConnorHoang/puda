#include "nibble_bus.h"

#include <string.h>

static void put_nibble(uint32_t *words, uint32_t index, uint8_t nibble) {
    uint32_t word = index / NIBBLES_PER_WORD;
    uint32_t shift = (index % NIBBLES_PER_WORD) * 4;

    words[word] |= ((uint32_t)(nibble & 0x0F)) << shift;
}

static uint8_t get_nibble(const uint32_t *words, uint32_t index) {
    uint32_t word = index / NIBBLES_PER_WORD;
    uint32_t shift = (index % NIBBLES_PER_WORD) * 4;

    return (words[word] >> shift) & 0x0F;
}

static void put_byte(uint32_t *words, uint32_t *nibble_index, uint8_t value) {
    put_nibble(words, (*nibble_index)++, value & 0x0F);
    put_nibble(words, (*nibble_index)++, value >> 4);
}

static uint8_t get_byte(const uint32_t *words, uint32_t *nibble_index) {
    uint8_t low = get_nibble(words, (*nibble_index)++);
    uint8_t high = get_nibble(words, (*nibble_index)++);

    return low | (high << 4);
}

void nibble_pack_block(const mac_block_t *block, uint32_t words[BLOCK_WORDS]) {
    memset(words, 0, BLOCK_WORDS * sizeof(uint32_t));

    uint32_t nibble_index = 0;

    // Send all A values, followed by all B values.
    for (uint32_t i = 0; i < BLOCK_LEN; i++) {
        uint16_t value = (uint16_t)block->a[i];

        put_byte(words, &nibble_index, value & 0xFF);
        put_byte(words, &nibble_index, value >> 8);
    }

    for (uint32_t i = 0; i < BLOCK_LEN; i++) {
        uint16_t value = (uint16_t)block->b[i];

        put_byte(words, &nibble_index, value & 0xFF);
        put_byte(words, &nibble_index, value >> 8);
    }
}

void nibble_unpack_block(const uint32_t words[BLOCK_WORDS], mac_block_t *block) {
    uint32_t nibble_index = 0;

    for (uint32_t i = 0; i < BLOCK_LEN; i++) {
        uint16_t low = get_byte(words, &nibble_index);
        uint16_t high = get_byte(words, &nibble_index);

        block->a[i] = (int16_t)(low | (high << 8));
    }

    for (uint32_t i = 0; i < BLOCK_LEN; i++) {
        uint16_t low = get_byte(words, &nibble_index);
        uint16_t high = get_byte(words, &nibble_index);

        block->b[i] = (int16_t)(low | (high << 8));
    }
}

void nibble_pack_result(int64_t result, uint32_t words[RESULT_WORDS]) {
    memset(words, 0, RESULT_WORDS * sizeof(uint32_t));

    uint64_t value = (uint64_t)result;
    uint32_t nibble_index = 0;

    for (uint32_t i = 0; i < 8; i++) {
        put_byte(words, &nibble_index, (value >> (8 * i)) & 0xFF);
    }
}

int64_t nibble_unpack_result(const uint32_t words[RESULT_WORDS]) {
    uint64_t value = 0;
    uint32_t nibble_index = 0;

    for (uint32_t i = 0; i < 8; i++) {
        uint64_t byte = get_byte(words, &nibble_index);
        value |= byte << (8 * i);
    }

    return (int64_t)value;
}
