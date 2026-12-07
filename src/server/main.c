#include "conquest/server.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void usage(const char *prog) {
    fprintf(stderr,
        "usage: %s [options]\n"
        "  --bind IP            listen address (default %s)\n"
        "  --port N             TCP port, 0 = any free port (default %d); prints 'LISTENING <port>'\n"
        "  --max-clients N      all workers together (default %d)\n"
        "  --max-workers N      match worker processes (default %d)\n"
        "  --per-worker N       clients per mock match (default %d)\n"
        "  --handshake-ms N / --idle-ms N / --stall-ms N / --worker-idle-ms N / --shutdown-ms N\n"
        "  --log-dir DIR        per-worker log files (default: stderr)\n",
        prog, CQ_DEFAULT_BIND, CQ_DEFAULT_PORT, CQ_DEFAULT_MAX_CLIENTS, CQ_DEFAULT_MAX_WORKERS, CQ_DEFAULT_PER_WORKER);
}

static int parse_int(const char *s, int lo, int hi, const char *name) {
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno || *end || v < lo || v > hi) { fprintf(stderr, "invalid value for %s: %s\n", name, s); exit(2); }
    return (int)v;
}

int main(int argc, char **argv) {
    ServerConfig cfg;
    server_config_defaults(&cfg);
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(argv[0]); return 0; }
        if (!v) { usage(argv[0]); return 2; }
        i++;
        if (!strcmp(a, "--bind")) snprintf(cfg.bind_ip, sizeof(cfg.bind_ip), "%s", v);
        else if (!strcmp(a, "--port")) cfg.port = (uint16_t)parse_int(v, 0, 65535, a);
        else if (!strcmp(a, "--max-clients")) cfg.max_clients = parse_int(v, 1, 100000, a);
        else if (!strcmp(a, "--max-workers")) cfg.max_workers = parse_int(v, 1, 64, a);
        else if (!strcmp(a, "--per-worker")) cfg.per_worker = parse_int(v, 1, 10000, a);
        else if (!strcmp(a, "--handshake-ms")) cfg.handshake_ms = parse_int(v, 1, 3600000, a);
        else if (!strcmp(a, "--idle-ms")) cfg.idle_ms = parse_int(v, 1, 86400000, a);
        else if (!strcmp(a, "--stall-ms")) cfg.stall_ms = parse_int(v, 1, 3600000, a);
        else if (!strcmp(a, "--worker-idle-ms")) cfg.worker_idle_ms = parse_int(v, 1, 86400000, a);
        else if (!strcmp(a, "--shutdown-ms")) cfg.shutdown_ms = parse_int(v, 1, 600000, a);
        else if (!strcmp(a, "--log-dir")) { snprintf(cfg.log_dir, sizeof(cfg.log_dir), "%s", v); mkdir(v, 0755); }
        else { usage(argv[0]); return 2; }
    }
    return supervisor_run(&cfg);
}
