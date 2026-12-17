#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hardware/sync.h"
#include "pico/stdio_usb.h"
#include "pico/stdlib.h"

#include "bus_config.h"
#include "core1.h"
#include "drivers/sd_card.h"
#include "scheduler.h"

#define ROWS  2u
#define INNER 128u
#define COLS  2u

// Raw SD block layout for a dedicated test SD card (one 512-byte block each).
#define SD_MAGIC          0x50554441u /* "PUDA" */
#define SD_BLOCK_HEADER   2048u
#define SD_BLOCK_MATRIX_A 2049u
#define SD_BLOCK_MATRIX_B 2050u
#define SD_BLOCK_MATRIX_C 2051u

typedef struct {
    uint32_t magic;
    uint32_t rows;
    uint32_t inner;
    uint32_t cols;
} sd_matrix_header_t;

typedef struct {
    const int16_t *A;
    const int16_t *B;
    int64_t *C_ref;
    uint32_t rows;
    uint32_t inner;
    uint32_t cols;
} ref_matmul_args_t;

static int16_t A[ROWS * INNER];
static int16_t B[INNER * COLS];
static int64_t C[ROWS * COLS];
static int64_t C_ref[ROWS * COLS];

_Static_assert(sizeof(A) <= SD_BLOCK_SIZE, "Matrix A must fit in one SD block");
_Static_assert(sizeof(B) <= SD_BLOCK_SIZE, "Matrix B must fit in one SD block");
_Static_assert(sizeof(C) <= SD_BLOCK_SIZE, "Matrix C must fit in one SD block");

static void fill_test_matrices(void) {
    for (uint32_t r = 0; r < ROWS; r++) {
        for (uint32_t k = 0; k < INNER; k++) {
            A[r * INNER + k] = (int16_t)(r + 1);
        }
    }

    for (uint32_t k = 0; k < INNER; k++) {
        for (uint32_t c = 0; c < COLS; c++) {
            B[k * COLS + c] = (int16_t)(c + 1);
        }
    }
}

// Compute the expected matrix product on Core 1 to verify worker results.
static int64_t reference_matmul_core1(const void *arg) {
    const ref_matmul_args_t *args = (const ref_matmul_args_t *)arg;
    if (args == NULL) {
        return 0;
    }

    for (uint32_t r = 0; r < args->rows; r++) {
        for (uint32_t c = 0; c < args->cols; c++) {
            int64_t sum = 0;
            for (uint32_t k = 0; k < args->inner; k++) {
                sum += (int64_t)args->A[r * args->inner + k] *
                       (int64_t)args->B[k * args->cols + c];
            }
            args->C_ref[r * args->cols + c] = sum;
        }
    }

    return 1;
}

static bool sd_write_padded_block(uint32_t block_idx, const void *data, size_t len) {
    uint8_t buf[SD_BLOCK_SIZE];
    memset(buf, 0, sizeof(buf));
    memcpy(buf, data, len);
    return sd_card_write_block(block_idx, buf);
}

static bool sd_read_padded_block(uint32_t block_idx, void *data, size_t len) {
    uint8_t buf[SD_BLOCK_SIZE];
    if (!sd_card_read_block(block_idx, buf)) {
        return false;
    }
    memcpy(data, buf, len);
    return true;
}

typedef struct {
    uint8_t buf_a[SD_BLOCK_SIZE];
    uint8_t buf_b[SD_BLOCK_SIZE];
    volatile bool done;
    volatile bool ok;
} sd_async_load_t;

static sd_async_load_t g_sd_load;

static void on_matrix_b_loaded(bool ok, void *user_data) {
    sd_async_load_t *state = (sd_async_load_t *)user_data;
    state->ok = ok;
    state->done = true;
}

static void on_matrix_a_loaded(bool ok, void *user_data) {
    sd_async_load_t *state = (sd_async_load_t *)user_data;
    if (!ok || !sd_card_read_block_async(SD_BLOCK_MATRIX_B, state->buf_b,
                                          on_matrix_b_loaded, state)) {
        state->ok = false;
        state->done = true;
    }
}

static bool sd_load_matrices_async(void) {
    g_sd_load.done = false;
    g_sd_load.ok = false;

    if (!sd_card_read_block_async(SD_BLOCK_MATRIX_A, g_sd_load.buf_a,
                                  on_matrix_a_loaded, &g_sd_load)) {
        return false;
    }

    // Sleep in __wfe() until PIO2_IRQ_0 + DMA_IRQ_0 finish both block reads.
    while (!g_sd_load.done) {
        __wfe();
    }

    if (!g_sd_load.ok) {
        return false;
    }

    memcpy(A, g_sd_load.buf_a, sizeof(A));
    memcpy(B, g_sd_load.buf_b, sizeof(B));
    return true;
}

// Try initializing the SD card and loading A and B from raw blocks.
// If the card has not been seeded yet, write the test matrices first.
static bool sd_prepare_matrices(void) {
    if (!sd_card_init()) {
        return false;
    }

    printf("SD card ready (%s, %lu Hz)\n",
           sd_card_is_sdhc() ? "SDHC/SDXC" : "SDSC",
           (unsigned long)sd_card_get_baudrate());

    sd_matrix_header_t hdr;
    if (!sd_read_padded_block(SD_BLOCK_HEADER, &hdr, sizeof(hdr))) {
        printf("SD card: failed to read header block\n");
        return false;
    }

    if (hdr.magic != SD_MAGIC ||
        hdr.rows != ROWS ||
        hdr.inner != INNER ||
        hdr.cols != COLS) {
        printf("SD card: seeding test matrices A and B to blocks %u..%u\n",
               SD_BLOCK_HEADER, SD_BLOCK_MATRIX_B);

        hdr.magic = SD_MAGIC;
        hdr.rows = ROWS;
        hdr.inner = INNER;
        hdr.cols = COLS;

        if (!sd_write_padded_block(SD_BLOCK_HEADER, &hdr, sizeof(hdr)) ||
            !sd_write_padded_block(SD_BLOCK_MATRIX_A, A, sizeof(A)) ||
            !sd_write_padded_block(SD_BLOCK_MATRIX_B, B, sizeof(B))) {
            printf("SD card: failed to write initial matrices\n");
            return false;
        }
    } else {
        printf("SD card: found existing PUDA header (%lux%lu * %lux%lu) at block %u\n",
               (unsigned long)hdr.rows, (unsigned long)hdr.inner,
               (unsigned long)hdr.inner, (unsigned long)hdr.cols,
               SD_BLOCK_HEADER);
    }

    if (!sd_read_padded_block(SD_BLOCK_MATRIX_A, A, sizeof(A)) ||
        !sd_read_padded_block(SD_BLOCK_MATRIX_B, B, sizeof(B))) {
        printf("SD card: failed to read matrices A and B\n");
        return false;
    }

    printf("Loaded matrices A and B from SD card\n");
    return true;
}

static bool sd_save_and_verify_result(void) {
    if (!sd_write_padded_block(SD_BLOCK_MATRIX_C, C, sizeof(C))) {
        printf("SD card: failed to write result matrix C\n");
        return false;
    }

    int64_t C_sd[ROWS * COLS];
    if (!sd_read_padded_block(SD_BLOCK_MATRIX_C, C_sd, sizeof(C_sd))) {
        printf("SD card: failed to read back result matrix C\n");
        return false;
    }

    bool match = (memcmp(C, C_sd, sizeof(C)) == 0);
    printf("SD card result write/readback: %s\n", match ? "PASS" : "FAIL");
    return match;
}

static void print_matrix(const char *label, const int64_t *mat, uint32_t rows, uint32_t cols) {
    printf("%s:\n", label);
    for (uint32_t r = 0; r < rows; r++) {
        for (uint32_t c = 0; c < cols; c++) {
            printf("%lld ", (long long)mat[r * cols + c]);
        }
        printf("\n");
    }
}

static void led_init(void) {
#ifdef PICO_DEFAULT_LED_PIN
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN, false);
#endif
}

static void led_set(bool on) {
#ifdef PICO_DEFAULT_LED_PIN
    gpio_put(PICO_DEFAULT_LED_PIN, on);
#else
    (void)on;
#endif
}

static void blink_forever(uint32_t period_ms) {
    bool on = false;
    while (true) {
        on = !on;
        led_set(on);
        sleep_ms(period_ms);
    }
}

static void wait_for_usb_terminal(void) {
    bool led_on = false;
    while (!stdio_usb_connected()) {
        led_on = !led_on;
        led_set(led_on);
        sleep_ms(250);
    }
    led_set(false);
    // Brief settle delay so picocom or stty+cat catches the first lines.
    sleep_ms(500);
}

static bool run_matrix_test(bool using_sd) {
    if (using_sd) {
        memset(A, 0, sizeof(A));
        memset(B, 0, sizeof(B));
        if (!sd_load_matrices_async()) {
            printf("SD card: failed to read matrices A and B\n");
            return false;
        }
        printf("Loaded matrices A and B from SD card (async IRQ/DMA)\n");
    } else {
        fill_test_matrices();
    }

    ref_matmul_args_t ref_args = {
        .A = A,
        .B = B,
        .C_ref = C_ref,
        .rows = ROWS,
        .inner = INNER,
        .cols = COLS
    };
    bool ref_submitted = (core1_submit(reference_matmul_core1, &ref_args) != 0);

    if (!scheduler_start(A, B, C, ROWS, INNER, COLS)) {
        printf("ERROR: Scheduler start failed\n");
        return false;
    }
    printf("Scheduler started (%ux%u * %ux%u)\n", ROWS, INNER, INNER, COLS);

    uint32_t last_status_ms = to_ms_since_boot(get_absolute_time());
    while (!scheduler_is_complete()) {
        scheduler_run();
        uint32_t now_ms = to_ms_since_boot(get_absolute_time());
        if (now_ms - last_status_ms >= 3000u) {
            last_status_ms = now_ms;
            scheduler_print_status();
        }
    }

    print_matrix("Result (Workers)", C, ROWS, COLS);

    bool passed = false;
    if (ref_submitted) {
        int64_t ref_status = 0;
        if (core1_collect(&ref_status, 5000) && ref_status == 1) {
            print_matrix("Expected (Core 1)", C_ref, ROWS, COLS);

            passed = true;
            for (uint32_t i = 0; i < ROWS * COLS; i++) {
                if (C[i] != C_ref[i]) {
                    passed = false;
                    break;
                }
            }
            printf("Matrix multiplication check: %s\n", passed ? "PASS" : "FAIL");
        } else {
            printf("WARNING: Core 1 reference check timed out\n");
        }
    }

    if (using_sd) {
        if (!sd_save_and_verify_result()) {
            passed = false;
        }
    }

    printf("Matrix multiplication complete!\n");
    return passed;
}

int main(void) {
    stdio_init_all();
    led_init();
    core1_init();

    if (!scheduler_init()) {
        blink_forever(100);
    }

    // Slow-blink LED until a serial monitor opens, so output is never missed.
    wait_for_usb_terminal();

    printf("PUDA Master starting...\n");
    for (uint32_t i = 0; i < NUM_WORKERS; i++) {
        printf("Worker %lu pins: DATA=GPIO%u..%u, CLK=GPIO%u, READY=GPIO%u\n",
               (unsigned long)(i + 1),
               worker_pins[i].data_base,
               worker_pins[i].data_base + DATA_WIDTH - 1,
               worker_pins[i].clock_pin,
               worker_pins[i].ready_pin);
    }
    printf("SD SPI pins:   SCK=GPIO%u, MOSI=GPIO%u, MISO=GPIO%u, CS=GPIO%u (PIO2)\n",
           SD_PIN_SCK, SD_PIN_MOSI, SD_PIN_MISO, SD_PIN_CS);
    printf("Scheduler initialized (%u worker channels)\n", NUM_WORKERS);
    scheduler_print_status();

    fill_test_matrices();
    bool using_sd = sd_prepare_matrices();
    if (!using_sd) {
        printf("SD card not detected; running with built-in RAM test matrices.\n");
    }

    bool passed = run_matrix_test(using_sd);
    led_set(passed);

    printf("Press 'r' or ENTER in picocom to run again.\n");
    while (true) {
        int ch = getchar_timeout_us(100000);
        if (ch == 'r' || ch == 'R' || ch == '\r' || ch == '\n') {
            printf("\n--- Re-running test ---\n");
            passed = run_matrix_test(using_sd);
            led_set(passed);
            printf("Press 'r' or ENTER in picocom to run again.\n");
        } else if (!passed) {
            // Fast blink if the last check failed.
            static bool blink_state = false;
            blink_state = !blink_state;
            led_set(blink_state);
        }
    }
}
