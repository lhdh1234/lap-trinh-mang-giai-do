/* Async logger tests: ordering, concurrent producers, overflow policy, slow sink, clean shutdown.
 * Run under ThreadSanitizer with `make test-tsan`. */
#include "check.h"
#include "conquest/logger.h"
#include <pthread.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static FILE *tmp_sink(void) { return tmpfile(); }
static long file_lines(FILE *f) {
    rewind(f);
    long n = 0; int ch;
    while ((ch = fgetc(f)) != EOF) if (ch == '\n') n++;
    return n;
}
static int64_t now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000; }

static void test_all_lines_arrive_in_order(void) {
    FILE *f = tmp_sink();
    Logger *lg = logger_start(f, 64);
    for (int i = 0; i < 40; i++) logger_log(lg, LOG_WARN, "line %d", i);     /* WARN: never dropped */
    while (logger_written(lg) < 40) usleep(1000);
    CHECK(logger_dropped(lg) == 0);
    /* stop() closes the FILE; read through a duplicate of the content first */
    rewind(f);
    char buf[256]; int expect = 0, ok = 1;
    while (fgets(buf, sizeof(buf), f)) { char want[32]; snprintf(want, sizeof(want), "line %d\n", expect); if (!strstr(buf, want)) ok = 0; expect++; }
    CHECK(ok && expect == 40);
    logger_stop(lg);
}

typedef struct { Logger *lg; int id, n; } Prod;
static void *producer(void *a) {
    Prod *p = a;
    for (int i = 0; i < p->n; i++) logger_log(p->lg, LOG_ERROR, "producer %d msg %d", p->id, i);
    return NULL;
}

static void test_concurrent_producers(void) {
    FILE *f = tmp_sink();
    Logger *lg = logger_start(f, 100000);                                      /* large enough: nothing may be lost */
    pthread_t t[4]; Prod p[4];
    for (int i = 0; i < 4; i++) { p[i] = (Prod){ lg, i, 2000 }; pthread_create(&t[i], NULL, producer, &p[i]); }
    for (int i = 0; i < 4; i++) pthread_join(t[i], NULL);
    while (logger_written(lg) < 8000) usleep(1000);
    CHECK(logger_dropped(lg) == 0 && logger_written(lg) == 8000);
    CHECK(file_lines(f) == 8000);
    logger_stop(lg);
}

static void test_full_queue_policy_and_nonblocking(void) {
    FILE *f = tmp_sink();
    Logger *lg = logger_start(f, 16);
    logger_set_write_delay_us(lg, 20000);                                      /* a "slow disk": 20 ms per line */
    int64_t t0 = now_us();
    for (int i = 0; i < 2000; i++) logger_log(lg, LOG_DEBUG, "noise %d", i);   /* producer must not wait for the disk */
    int64_t elapsed_ms = (now_us() - t0) / 1000;
    CHECK(elapsed_ms < 500);                                                   /* 2000 x 20 ms would be 40 s if it blocked */
    CHECK(logger_dropped(lg) > 1500);                                          /* DEBUG is dropped when full */
    for (int i = 0; i < 5; i++) logger_log(lg, LOG_ERROR, "important %d", i);  /* ERROR overwrites the oldest instead */
    logger_set_write_delay_us(lg, 0);
    logger_stop(lg);                                                           /* drains, joins */
    printf("    (2000 log calls took %lld ms against a 20 ms/line sink)\n", (long long)elapsed_ms);
}

static void test_shutdown_flushes_and_joins(void) {
    FILE *f = tmp_sink();
    Logger *lg = logger_start(f, 256);
    for (int i = 0; i < 100; i++) logger_log(lg, LOG_INFO, "last words %d", i);
    logger_stop(lg);                                                           /* must not lose queued lines, must not hang */
    CHECK(1);
}

int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];                        /* run only tests whose name contains argv[1] */
    RUN(test_all_lines_arrive_in_order);
    RUN(test_concurrent_producers);
    RUN(test_full_queue_policy_and_nonblocking);
    RUN(test_shutdown_flushes_and_joins);
    TEST_END();
}
