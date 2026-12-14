#include "core1.h"
#include "pico/multicore.h"
#include "pico/time.h"
#include "pico/util/queue.h"

typedef struct {
  core1_job_fn fn;
  const void *arguments;
} job_t;

static queue_t jobs;
static queue_t results;

static void core1_queue_handler(void) {
  job_t job;
  while (1) {
    queue_remove_blocking(&jobs, &job);
    int64_t result = job.fn(job.arguments);
    queue_add_blocking(&results, &result);
  }
}

void core1_init(void) {
  queue_init(&jobs, sizeof(job_t), 4);
  queue_init(&results, sizeof(int64_t), 4);
  multicore_launch_core1(core1_queue_handler);
}

int core1_submit(core1_job_fn func, const void *arg) {
  job_t job = {func, arg};
  return func && queue_try_add(
                     &jobs, &job); // And of function and queue add. if function
                                   // is null pointer, returns 0 so it prevents
                                   // sending null pointer to second core
}

int core1_collect(int64_t *result, uint32_t timeout_ms) {
  absolute_time_t deadline = make_timeout_time_ms(
      timeout_ms); // set timeout for collect job based on absolute time.
  while (!queue_try_remove(&results, result)) {
    if (time_reached(deadline))
      return 0;
    tight_loop_contents(); // some kind of intent descriptor I dont fully
                           // understand
  }
  return 1;
}
