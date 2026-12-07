#include "conquest/logger.h"
#include "conquest/net_config.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef struct { LogLevel level; char text[CQ_LOG_LINE_MAX]; } LogEntry;

struct Logger {
    FILE *out;
    LogEntry *ring;
    size_t cap, head, count;         /* protected by mu */
    size_t dropped, written;
    int stopping;
    unsigned delay_us;
    pthread_mutex_t mu;
    pthread_cond_t not_empty;
    pthread_t thread;
};

static const char *const level_name[] = { "DEBUG", "INFO", "WARN", "ERROR" };

/* Consumer: pop a batch under the lock, write it after releasing the lock. */
static void *consumer(void *arg) {
    Logger *lg = arg;
    enum { BATCH = 32 };
    LogEntry batch[BATCH];
    for (;;) {
        size_t n = 0;
        pthread_mutex_lock(&lg->mu);
        while (lg->count == 0 && !lg->stopping) pthread_cond_wait(&lg->not_empty, &lg->mu);
        if (lg->count == 0 && lg->stopping) { pthread_mutex_unlock(&lg->mu); break; }
        while (lg->count > 0 && n < BATCH) {
            batch[n++] = lg->ring[lg->head];
            lg->head = (lg->head + 1) % lg->cap;
            lg->count--;
        }
        unsigned d = lg->delay_us;
        pthread_mutex_unlock(&lg->mu);
        for (size_t i = 0; i < n; i++) {               /* file I/O happens without the mutex */
            fputs(batch[i].text, lg->out);
            if (d) usleep(d);
        }
        fflush(lg->out);
        pthread_mutex_lock(&lg->mu);
        lg->written += n;
        pthread_mutex_unlock(&lg->mu);
    }
    return NULL;
}

Logger *logger_start(FILE *out, size_t qlen) {
    Logger *lg = calloc(1, sizeof(*lg));
    if (!lg) return NULL;
    lg->out = out;
    lg->cap = qlen ? qlen : CQ_LOG_QUEUE_LEN;
    lg->ring = calloc(lg->cap, sizeof(LogEntry));
    if (!lg->ring) { free(lg); return NULL; }
    pthread_mutex_init(&lg->mu, NULL);
    pthread_cond_init(&lg->not_empty, NULL);
    if (pthread_create(&lg->thread, NULL, consumer, lg) != 0) {
        free(lg->ring); free(lg);
        return NULL;
    }
    return lg;
}

void logger_log(Logger *lg, LogLevel level, const char *fmt, ...) {
    if (!lg) return;
    LogEntry e;                                   /* formatted outside the lock */
    struct timespec ts;
    struct tm tmv;
    clock_gettime(CLOCK_REALTIME, &ts);
    localtime_r(&ts.tv_sec, &tmv);
    int n = snprintf(e.text, sizeof(e.text), "%02d:%02d:%02d.%03ld [%s] ", tmv.tm_hour, tmv.tm_min, tmv.tm_sec, ts.tv_nsec / 1000000, level_name[level]);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(e.text + n, sizeof(e.text) - (size_t)n - 1, fmt, ap);
    va_end(ap);
    size_t len = strlen(e.text);
    e.text[len] = '\n';
    e.text[len + 1] = '\0';
    e.level = level;

    pthread_mutex_lock(&lg->mu);
    if (lg->count == lg->cap) {
        if (level < LOG_WARN) { lg->dropped++; pthread_mutex_unlock(&lg->mu); return; }
        lg->head = (lg->head + 1) % lg->cap;      /* overwrite the oldest line */
        lg->count--;
        lg->dropped++;
    }
    lg->ring[(lg->head + lg->count) % lg->cap] = e;
    lg->count++;
    pthread_cond_signal(&lg->not_empty);
    pthread_mutex_unlock(&lg->mu);
}

size_t logger_dropped(Logger *lg) {
    pthread_mutex_lock(&lg->mu); size_t v = lg->dropped; pthread_mutex_unlock(&lg->mu); return v;
}
size_t logger_written(Logger *lg) {
    pthread_mutex_lock(&lg->mu); size_t v = lg->written; pthread_mutex_unlock(&lg->mu); return v;
}
void logger_set_write_delay_us(Logger *lg, unsigned us) {
    pthread_mutex_lock(&lg->mu); lg->delay_us = us; pthread_mutex_unlock(&lg->mu);
}

void logger_stop(Logger *lg) {
    if (!lg) return;
    pthread_mutex_lock(&lg->mu);
    lg->stopping = 1;
    pthread_cond_signal(&lg->not_empty);
    pthread_mutex_unlock(&lg->mu);
    pthread_join(lg->thread, NULL);
    size_t dropped = lg->dropped;
    if (dropped) fprintf(lg->out, "-- logger: %zu line(s) dropped under load\n", dropped);
    fflush(lg->out);
    if (lg->out != stderr && lg->out != stdout) fclose(lg->out);
    pthread_mutex_destroy(&lg->mu);
    pthread_cond_destroy(&lg->not_empty);
    free(lg->ring);
    free(lg);
}
