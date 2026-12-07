#ifndef CONQUEST_NETUTIL_H
#define CONQUEST_NETUTIL_H
#include <stdbool.h>
#include <stdint.h>

int64_t cq_now_ms(void);                         /* CLOCK_MONOTONIC */
int cq_set_nonblock(int fd);                     /* fcntl(F_SETFL, O_NONBLOCK); 0 / -1 */
int cq_set_cloexec(int fd);
void cq_ignore_sigpipe(void);                    /* a write to a closed peer returns EPIPE instead of killing us */
/* socket + SO_REUSEADDR + bind + listen on an IPv4 address; non-blocking. Returns fd or -1 (errno set). *port_out gets the bound port. */
int cq_listen_tcp(const char *ip, uint16_t port, int backlog, uint16_t *port_out);
/* Non-blocking connect to an IPv4 address. Returns fd (connect may still be in progress: EINPROGRESS is hidden) or -1. */
int cq_connect_start(const char *ip, uint16_t port);
/* Self-pipe: a signal handler writes one byte, the poll loop reads it. Both ends non-blocking + cloexec. */
int cq_selfpipe_create(int fds[2]);
#endif
