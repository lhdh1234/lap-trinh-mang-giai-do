/* Load generator: N concurrent clients on localhost, each doing R verified ECHO round trips.
 * Reports successes, failures, latency percentiles and the server tree's CPU time / peak memory (from /proc).
 *   cq_stress --port P [--host IP] [--clients N] [--rounds R] [--payload BYTES] [--server-pid PID] */
#include "conquest/netclient.h"
#include "conquest/netutil.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int64_t now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000; }

/* ---- server tree resources: supervisor + direct children (the workers) ---- */
static long proc_ticks(int pid) {
    char path[64], buf[1024];
    snprintf(path, sizeof(path), "/proc/%d/stat", pid);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t r = fread(buf, 1, sizeof(buf) - 1, f); fclose(f); buf[r] = 0;
    char *rp = strrchr(buf, ')');
    long ut = 0, st = 0;
    if (rp) sscanf(rp + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %ld %ld", &ut, &st);
    return ut + st;
}
static long proc_rss_kb(int pid) {
    char path[64], line[256];
    snprintf(path, sizeof(path), "/proc/%d/status", pid);
    FILE *f = fopen(path, "r");
    long kb = 0;
    while (f && fgets(line, sizeof(line), f)) if (sscanf(line, "VmRSS: %ld kB", &kb) == 1) break;
    if (f) fclose(f);
    return kb;
}
static int tree_pids(int root, int *out, int max) {
    int n = 0;
    out[n++] = root;
    DIR *d = opendir("/proc");
    struct dirent *e;
    while (d && (e = readdir(d)) != NULL) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[320], buf[512];
        snprintf(path, sizeof(path), "/proc/%s/stat", e->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        size_t r = fread(buf, 1, sizeof(buf) - 1, f); fclose(f); buf[r] = 0;
        char *rp = strrchr(buf, ')'); int ppid;
        if (rp && sscanf(rp + 2, "%*c %d", &ppid) == 1 && ppid == root && n < max) out[n++] = atoi(e->d_name);
    }
    if (d) closedir(d);
    return n;
}
static void tree_sample(int root, long *ticks, long *rss_kb, int *nproc) {
    int pids[64];
    int n = tree_pids(root, pids, 64);
    *ticks = 0; *rss_kb = 0;
    for (int i = 0; i < n; i++) { *ticks += proc_ticks(pids[i]); *rss_kb += proc_rss_kb(pids[i]); }
    *nproc = n;
}

static int cmp_i64(const void *a, const void *b) { int64_t x = *(const int64_t *)a, y = *(const int64_t *)b; return x < y ? -1 : x > y; }

typedef struct { NetClient nc; int done, sent_round; int64_t t_sent; bool waiting, failed; } Cl;

int main(int argc, char **argv) {
    const char *host = "127.0.0.1";
    int port = 0, clients = 10, rounds = 50, payload = 256, server_pid = 0;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--host")) host = argv[i + 1];
        else if (!strcmp(argv[i], "--port")) port = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--clients")) clients = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--rounds")) rounds = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--payload")) payload = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--server-pid")) server_pid = atoi(argv[i + 1]);
        else { fprintf(stderr, "bad option %s\n", argv[i]); return 2; }
    }
    if (!port || clients < 1 || rounds < 1 || payload < 0 || payload > (int)CQ_MAX_PAYLOAD) { fprintf(stderr, "usage: %s --port P [--clients N] [--rounds R] [--payload B] [--server-pid PID]\n", argv[0]); return 2; }

    Cl *cl = calloc((size_t)clients, sizeof(Cl));
    int64_t *lat = malloc((size_t)clients * (size_t)rounds * sizeof(int64_t));
    uint8_t *body = malloc((size_t)payload + 1);
    if (!cl || !lat || !body) return 1;
    for (int i = 0; i < payload; i++) body[i] = (uint8_t)(i * 7 + 3);
    long t0ticks = 0, rss_peak = 0, rss_now; int nproc_peak = 0, nproc;
    if (server_pid) tree_sample(server_pid, &t0ticks, &rss_now, &nproc);

    /* connect everyone at once (non-blocking), wait for all handshakes */
    int connect_fail = 0;
    int64_t t_conn0 = now_us();
    for (int i = 0; i < clients; i++) {
        char name[24]; snprintf(name, sizeof(name), "stress-%d", i);
        if (nc_connect(&cl[i].nc, host, (uint16_t)port, name, 10000) < 0) { cl[i].failed = true; connect_fail++; }
    }
    int64_t deadline = cq_now_ms() + 15000;
    for (;;) {
        struct pollfd *p = calloc((size_t)clients, sizeof(*p));
        int pending = 0;
        for (int i = 0; i < clients; i++) {
            p[i].fd = cl[i].failed ? -1 : nc_fd(&cl[i].nc);
            p[i].events = cl[i].failed ? 0 : nc_events(&cl[i].nc);
            if (!cl[i].failed && cl[i].nc.state != NC_READY) pending++;
        }
        if (!pending || cq_now_ms() > deadline) { free(p); break; }
        poll(p, (nfds_t)clients, 100);
        for (int i = 0; i < clients; i++) {
            if (cl[i].failed) continue;
            nc_pump(&cl[i].nc, p[i].revents);
            NcEvent *e;
            while ((e = nc_next_event(&cl[i].nc)) != NULL) nc_event_free(e);   /* WELCOME */
            if (cl[i].nc.state == NC_CLOSED) { cl[i].failed = true; connect_fail++; }
        }
        free(p);
    }
    for (int i = 0; i < clients; i++) if (!cl[i].failed && cl[i].nc.state != NC_READY) { cl[i].failed = true; connect_fail++; }
    int64_t t_conn = now_us() - t_conn0;
    int connected = clients - connect_fail;

    /* traffic */
    int64_t t_run0 = now_us(), nlat = 0;
    long errors = 0, replies = 0;
    int active = connected;
    int64_t t_sample = 0;
    int64_t t_limit = now_us() + 120000000;
    while (active > 0 && now_us() < t_limit) {
        struct pollfd *p = calloc((size_t)clients, sizeof(*p));
        for (int i = 0; i < clients; i++) {
            Cl *c = &cl[i];
            p[i].fd = -1;
            if (c->failed || c->done) continue;
            if (!c->waiting && c->sent_round < rounds) {
                uint32_t id = nc_send(&c->nc, CQ_ECHO, body, (size_t)payload);
                if (id) { c->waiting = true; c->t_sent = now_us(); c->sent_round++; }
            }
            p[i].fd = nc_fd(&c->nc); p[i].events = nc_events(&c->nc);
        }
        poll(p, (nfds_t)clients, 100);
        for (int i = 0; i < clients; i++) {
            Cl *c = &cl[i];
            if (c->failed || c->done) continue;
            nc_pump(&c->nc, p[i].revents);
            NcEvent *e;
            while ((e = nc_next_event(&c->nc)) != NULL) {
                if (e->type == CQ_ECHO && c->waiting && e->plen == (uint32_t)payload && (payload == 0 || !memcmp(e->payload, body, (size_t)payload))) {
                    lat[nlat++] = now_us() - c->t_sent;
                    replies++;
                    c->waiting = false;
                    if (c->sent_round >= rounds) { c->done = 1; active--; }
                } else { errors++; }
                nc_event_free(e);
            }
            if (c->nc.state == NC_CLOSED && !c->done) { c->failed = true; errors++; active--; }
        }
        free(p);
        if (server_pid && now_us() - t_sample > 100000) {
            t_sample = now_us();
            long tk; tree_sample(server_pid, &tk, &rss_now, &nproc);
            if (rss_now > rss_peak) rss_peak = rss_now;
            if (nproc > nproc_peak) nproc_peak = nproc;
        }
    }
    int64_t t_run = now_us() - t_run0;
    long t1ticks = 0;
    if (server_pid) { tree_sample(server_pid, &t1ticks, &rss_now, &nproc); if (rss_now > rss_peak) rss_peak = rss_now; if (nproc > nproc_peak) nproc_peak = nproc; }
    for (int i = 0; i < clients; i++) if (!cl[i].failed || cl[i].nc.fd >= 0) nc_close(&cl[i].nc, true);

    qsort(lat, (size_t)nlat, sizeof(int64_t), cmp_i64);
    #define PCT(q) (nlat ? (double)lat[(size_t)((double)(nlat - 1) * (q))] / 1000.0 : 0.0)
    long hz = sysconf(_SC_CLK_TCK);
    long expected = (long)connected * rounds;
    printf("clients=%d connected=%d connect_failures=%d connect_time=%.0fms\n", clients, connected, connect_fail, (double)t_conn / 1000.0);
    printf("rounds/client=%d payload=%dB echoes_ok=%ld/%ld errors=%ld wall=%.2fs throughput=%.0f echo/s\n", rounds, payload, replies, expected, errors, (double)t_run / 1e6, t_run ? (double)replies * 1e6 / (double)t_run : 0.0);
    printf("latency ms: p50=%.3f p95=%.3f p99=%.3f max=%.3f\n", PCT(0.5), PCT(0.95), PCT(0.99), PCT(1.0));
    if (server_pid) printf("server tree: %d process(es) peak, cpu=%.2fs, peak RSS=%.1f MB\n", nproc_peak, hz ? (double)(t1ticks - t0ticks) / (double)hz : 0.0, (double)rss_peak / 1024.0);
    free(cl); free(lat); free(body);
    return (connect_fail == 0 && errors == 0 && replies == expected) ? 0 : 1;
}
