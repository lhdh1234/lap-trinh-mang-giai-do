#ifndef CONQUEST_LOGGER_H
#define CONQUEST_LOGGER_H
#include <stdio.h>
#include <stddef.h>

/* Asynchronous logger: producers format a line and push it into a bounded queue; one consumer thread
 * writes it. The consumer never touches game/network state, and producers never wait on file I/O.
 * Full-queue policy: DEBUG/INFO lines are dropped; WARN/ERROR overwrite the oldest queued line.
 * Producers therefore never block. Drops are counted and reported on stop. */
typedef enum { LOG_DEBUG, LOG_INFO, LOG_WARN, LOG_ERROR } LogLevel;
typedef struct Logger Logger;

/* Writes to `out` (the logger owns and closes it unless it is stderr/stdout). qlen = queue capacity. */
Logger *logger_start(FILE *out, size_t qlen);
void logger_log(Logger *lg, LogLevel level, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
size_t logger_dropped(Logger *lg);
size_t logger_written(Logger *lg);
/* Test hook: the consumer sleeps this long after every line, simulating a slow disk. */
void logger_set_write_delay_us(Logger *lg, unsigned us);
/* Flushes the queue, stops and joins the thread, frees everything. */
void logger_stop(Logger *lg);
#endif
