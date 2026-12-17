#include "compute.h"
#include "core1.h"

typedef struct {
  const mac_block_t *block;
  uint32_t start, end; // bounds of MAC
} mac_range_t;

// Assembly program in mac_dsp.s which returns the sum of a[i] * b[i] looped for
// count elements. It takes two elementsts equally sized per step, so count must
// be even and non-zero.
int64_t mac_dsp(const int16_t *a, const int16_t *b, uint32_t count);

// c version of mac which works for index of any modolo
static int64_t mac_c(const int16_t *a, const int16_t *b, uint32_t count) {
  int64_t sum = 0;
  for (uint32_t i = 0; i < count; i++) {
    sum += (int32_t)a[i] * b[i];
  }
  return sum;
}

static int64_t mac_range(const void *arg) {
  const mac_range_t *range = arg;
  const int16_t *a = range->block->a +
                     range->start; // write range.block.a + range.start (slice
                                   // list) into int16_t to a pointer a
  const int16_t *b = range->block->b + range->start; // same as above for b
  uint32_t count = range->end - range->start;

  if (count != 0 && count % 2 == 0) {
    return mac_dsp(a, b, count);
  }
  return mac_c(a, b, count); // fallback if odd or zero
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
