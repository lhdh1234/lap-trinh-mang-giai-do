#ifndef CONQUEST_SERVER_H
#define CONQUEST_SERVER_H
#include <stdint.h>
#include "conquest/net_config.h"

typedef struct {
    char bind_ip[16];
    uint16_t port;                 /* 0 = pick a free port (printed on stdout) */
    int backlog;
    int max_clients, max_workers, per_worker;
    int handshake_ms, idle_ms, stall_ms, worker_idle_ms, shutdown_ms;
    char log_dir[256];             /* per-worker log files; empty = stderr */
} ServerConfig;

void server_config_defaults(ServerConfig *cfg);
/* Main server: listener + worker management. Returns the process exit code. */
int supervisor_run(const ServerConfig *cfg);
/* Match worker (runs in the forked child). ctl_fd is the supervisor control socket. Returns the exit code. */
int worker_run(const ServerConfig *cfg, uint32_t match_id, int ctl_fd);
#endif
