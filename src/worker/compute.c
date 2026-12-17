#include "compute.h"
#include "core1.h"

typedef struct {
    const mac_block_t *block;
    uint32_t start, end; // bounds of MAC
} mac_range_t;

static int64_t mac_range(const void *arg) {
    const mac_range_t *range = arg;
    int64_t sum = 0;

    for (uint32_t i = range->start; i < range->end; i++) {
        sum += (int32_t)range->block->a[i] * range->block->b[i];
    }

    return sum;
}


int64_t compute_mac_block(const mac_block_t *block) {
    mac_range_t lower = {block, 0, BLOCK_LEN / 2};
    mac_range_t upper = {block, BLOCK_LEN / 2, BLOCK_LEN};

    int queued = core1_submit(mac_range, &upper);
    int64_t sum = mac_range(&lower);

    if (!queued) { 
        return sum + mac_range(&upper);
    }

    int64_t upper_sum;
    while (!core1_collect(&upper_sum, 10)) {
    }
    return sum + upper_sum;
}
