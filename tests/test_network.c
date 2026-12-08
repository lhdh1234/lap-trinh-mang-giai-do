/* Integration tests: start the real cq_server (fork + exec) and talk to it over TCP on localhost.
 * Covers protocol errors, fragmentation, many clients, worker distribution, slow clients, descriptor leaks,
 * zombie reaping, worker crash isolation and graceful shutdown. Server binary: $CQ_SERVER_BIN or build/cq_server. */
#include "check.h"
#include "conquest/netbuf.h"
#include "conquest/netclient.h"
#include "conquest/netutil.h"
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---------- server process control ---------- */
typedef struct { pid_t pid; int port; } Srv;
static pid_t g_started[64];
static int g_nstarted;

static void kill_leftovers(void) { for (int i = 0; i < g_nstarted; i++) kill(g_started[i], SIGKILL); }

static Srv srv_start(const char *args) {
    const char *bin = getenv("CQ_SERVER_BIN");
    if (!bin) bin = "build/cq_server";
    char copy[512];
    snprintf(copy, sizeof(copy), "%s", args);
    char *argv[40];
    int n = 0;
    argv[n++] = (char *)bin; argv[n++] = "--port"; argv[n++] = "0"; argv[n++] = "--mode"; argv[n++] = "echo";   /* Phase 2 behaviour */
    for (char *t = strtok(copy, " "); t && n < 38; t = strtok(NULL, " ")) argv[n++] = t;
    argv[n] = NULL;
    int pfd[2];
    if (pipe(pfd) < 0) { perror("pipe"); exit(2); }
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(pfd[1], STDOUT_FILENO);
        int lg = open("build/test-server.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (lg >= 0) dup2(lg, STDERR_FILENO);
        close(pfd[0]); close(pfd[1]);
        execv(bin, argv);
        _exit(127);
    }
    close(pfd[1]);
    Srv s = { pid, 0 };
    char line[64] = "";
    size_t len = 0;
    struct pollfd p = { pfd[0], POLLIN, 0 };
    int64_t deadline = cq_now_ms() + 5000;
    while (len + 1 < sizeof(line) && cq_now_ms() < deadline && !memchr(line, '\n', len)) {
        if (poll(&p, 1, 200) > 0) { ssize_t r = read(pfd[0], line + len, sizeof(line) - 1 - len); if (r <= 0) break; len += (size_t)r; }
    }
    line[len] = 0;
    sscanf(line, "LISTENING %d", &s.port);
    close(pfd[0]);
    if (g_nstarted == 0) atexit(kill_leftovers);
    if (g_nstarted < 64) g_started[g_nstarted++] = pid;
    return s;
}

/* Returns the exit status (or 128+signal), -1 if it did not exit within timeout. */
static int srv_stop(Srv *s, int sig, int timeout_ms) {
    kill(s->pid, sig);
    int64_t deadline = cq_now_ms() + timeout_ms;
    while (cq_now_ms() < deadline) {
        int st;
        pid_t r = waitpid(s->pid, &st, WNOHANG);
        if (r == s->pid) {
            for (int i = 0; i < g_nstarted; i++) if (g_started[i] == s->pid) g_started[i] = g_started[--g_nstarted];
            return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
        }
        usleep(10000);
    }
    return -1;
}

/* ---------- /proc inspection ---------- */
static int children_of(pid_t parent, pid_t *out, int max, int *zombies) {
    int n = 0;
    if (zombies) *zombies = 0;
    DIR *d = opendir("/proc");
    struct dirent *e;
    while (d && (e = readdir(d)) != NULL) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[320], buf[512];
        snprintf(path, sizeof(path), "/proc/%s/stat", e->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        size_t r = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        buf[r] = 0;
        char *rp = strrchr(buf, ')');
        char state; int ppid;
        if (rp && sscanf(rp + 2, "%c %d", &state, &ppid) == 2 && ppid == parent) {
            if (state == 'Z' && zombies) (*zombies)++;
            if (n < max) out[n] = (pid_t)atoi(e->d_name);
            n++;
        }
    }
    if (d) closedir(d);
    return n;
}

static int fd_count(pid_t pid) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/fd", (int)pid);
    DIR *d = opendir(path);
    if (!d) return -1;
    int n = 0;
    while (readdir(d)) n++;
    closedir(d);
    return n - 3;                                            /* ".", "..", and the descriptor opendir itself uses */
}

static bool wait_children(pid_t parent, int want, int timeout_ms) {
    int64_t deadline = cq_now_ms() + timeout_ms;
    for (;;) {
        pid_t c[64]; int z;
        int n = children_of(parent, c, 64, &z);
        if (n == want) return true;
        if (cq_now_ms() > deadline) return false;
        usleep(20000);
    }
}

/* ---------- client helpers ---------- */
static bool nc_start(NetClient *c, int port, const char *name) {
    if (nc_connect(c, "127.0.0.1", (uint16_t)port, name, 3000) < 0) return false;
    NcEvent *e;
    while (c->state != NC_READY) {
        int r = nc_wait_event(c, &e, 3000);
        if (r <= 0) return false;
        nc_event_free(e);
    }
    return true;
}

static bool nc_expect(NetClient *c, uint8_t type, uint32_t req, const uint8_t *payload, size_t len, int timeout_ms) {
    NcEvent *e;
    if (nc_wait_event(c, &e, timeout_ms) != 1) return false;
    bool ok = e->type == type && e->request_id == req && e->plen == len && (len == 0 || memcmp(e->payload, payload, len) == 0);
    nc_event_free(e);
    return ok;
}

static int raw_connect(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port) };
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0) { close(fd); return -1; }
    return fd;
}

static bool send_all(int fd, const void *buf, size_t n) {
    const uint8_t *p = buf;
    while (n) { ssize_t w = send(fd, p, n, MSG_NOSIGNAL); if (w <= 0) return false; p += w; n -= (size_t)w; }
    return true;
}

static bool send_frame(int fd, uint8_t type, uint32_t req, const void *pl, size_t len) {
    static uint8_t buf[CQ_HDR_LEN + CQ_MAX_PAYLOAD];
    size_t n = cq_encode_frame(buf, sizeof(buf), type, req, pl, len);
    return n && send_all(fd, buf, n);
}

typedef struct { InBuf in; } Rx;
/* 1 = frame (payload copied to out, up to cap), 0 = timeout, -1 = EOF/error */
static int recv_frame(int fd, Rx *rx, CqHeader *h, uint8_t *out, size_t cap, int timeout_ms) {
    int64_t deadline = cq_now_ms() + timeout_ms;
    for (;;) {
        const uint8_t *pl;
        CqParse p = inbuf_next(&rx->in, h, &pl);
        if (p == CQ_PARSE_OK) { size_t n = h->payload_len < cap ? h->payload_len : cap; if (n) memcpy(out, pl, n); inbuf_pop(&rx->in, h); return 1; }
        if (p != CQ_PARSE_NEED_MORE) return -1;
        int64_t left = deadline - cq_now_ms();
        if (left <= 0) return 0;
        struct pollfd pf = { fd, POLLIN, 0 };
        if (poll(&pf, 1, (int)left) <= 0) continue;
        size_t added;
        IoStatus st = inbuf_fill(&rx->in, fd, &added);
        if (st == IO_EOF || st == IO_ERROR) return -1;
    }
}

static bool hello_raw(int fd, Rx *rx, uint32_t *match_id) {
    CqHeader h; uint8_t pl[64];
    if (!send_frame(fd, CQ_HELLO, 1, "raw", 3)) return false;
    if (recv_frame(fd, rx, &h, pl, sizeof(pl), 3000) != 1 || h.type != CQ_WELCOME) return false;
    uint32_t s, w;
    cq_welcome_unpack(pl, &s, match_id, &w);
    return true;
}

/* After a protocol violation the server must send ERROR(code) and close. */
static void expect_error_then_close(int fd, Rx *rx, int code) {
    CqHeader h; uint8_t pl[300];
    int r = recv_frame(fd, rx, &h, pl, sizeof(pl), 2000);
    CHECK(r == 1 && h.type == CQ_ERROR && cq_get_u16(pl) == code);
    if (!(r == 1 && h.type == CQ_ERROR && cq_get_u16(pl) == code)) printf("    got r=%d type=%d code=%d, wanted code %d\n", r, r == 1 ? h.type : -1, r == 1 ? cq_get_u16(pl) : -1, code);
    CHECK(recv_frame(fd, rx, &h, pl, sizeof(pl), 2000) == -1);
}

#define RX_INIT(rx) Rx rx; inbuf_init(&rx.in)
#define RX_FREE(rx) inbuf_free(&rx.in)

/* ============================ tests ============================ */

static void test_single_client_basic(void) {
    Srv s = srv_start("--per-worker 4 --worker-idle-ms 30000");
    CHECK(s.port > 0);
    NetClient c;
    CHECK(nc_start(&c, s.port, "alice"));
    CHECK(c.state == NC_READY && c.session >= 1 && c.match_id >= 1);
    pid_t kids[8]; int z;
    int nk = children_of(s.pid, kids, 8, &z);
    CHECK(nk == 1 && (pid_t)c.worker_pid == kids[0]);        /* WELCOME names a real child process of the server */
    uint8_t tok[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    uint32_t id = nc_send(&c, CQ_PING, tok, 8);
    CHECK(id && nc_expect(&c, CQ_PONG, id, tok, 8, 2000));
    id = nc_send(&c, CQ_ECHO, (const uint8_t *)"hello", 5);
    CHECK(id && nc_expect(&c, CQ_ECHO, id, (const uint8_t *)"hello", 5, 2000));
    id = nc_send(&c, CQ_ECHO, NULL, 0);
    CHECK(id && nc_expect(&c, CQ_ECHO, id, NULL, 0, 2000));
    static uint8_t big[CQ_MAX_PAYLOAD];
    for (size_t i = 0; i < sizeof(big); i++) big[i] = (uint8_t)(i * 31);
    id = nc_send(&c, CQ_ECHO, big, sizeof(big));
    CHECK(id && nc_expect(&c, CQ_ECHO, id, big, sizeof(big), 3000));   /* maximal frame */
    nc_close(&c, true);
    NetClient d;
    CHECK(nc_start(&d, s.port, "bob"));                      /* server unaffected by the goodbye */
    nc_close(&d, true);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_fragmented_and_coalesced_frames(void) {
    Srv s = srv_start("--per-worker 4 --worker-idle-ms 30000");
    int fd = raw_connect(s.port);
    RX_INIT(rx);
    uint8_t hello[CQ_HDR_LEN + 4];
    size_t n = cq_encode_frame(hello, sizeof(hello), CQ_HELLO, 1, (const uint8_t *)"frag", 4);
    for (size_t i = 0; i < n; i++) { CHECK(send(fd, hello + i, 1, MSG_NOSIGNAL) == 1); usleep(3000); }   /* one byte per TCP segment */
    CqHeader h; uint8_t pl[CQ_MAX_PAYLOAD];
    CHECK(recv_frame(fd, &rx, &h, pl, sizeof(pl), 3000) == 1 && h.type == CQ_WELCOME && h.request_id == 1);
    /* split in the middle of the header, then in the middle of the payload */
    uint8_t echo[CQ_HDR_LEN + 100];
    uint8_t body[100];
    for (int i = 0; i < 100; i++) body[i] = (uint8_t)(i + 5);
    n = cq_encode_frame(echo, sizeof(echo), CQ_ECHO, 9, body, sizeof(body));
    send_all(fd, echo, 5); usleep(60000); send_all(fd, echo + 5, 40); usleep(60000); send_all(fd, echo + 45, n - 45);
    CHECK(recv_frame(fd, &rx, &h, pl, sizeof(pl), 3000) == 1 && h.type == CQ_ECHO && h.request_id == 9 && h.payload_len == 100 && !memcmp(pl, body, 100));
    /* 50 frames in one send() */
    static uint8_t batch[50 * (CQ_HDR_LEN + 20)];
    size_t off = 0;
    for (int i = 0; i < 50; i++) { uint8_t p20[20]; memset(p20, i, sizeof(p20)); off += cq_encode_frame(batch + off, sizeof(batch) - off, CQ_ECHO, (uint32_t)(100 + i), p20, sizeof(p20)); }
    CHECK(send_all(fd, batch, off));
    int ok = 0;
    for (int i = 0; i < 50; i++) {
        if (recv_frame(fd, &rx, &h, pl, sizeof(pl), 3000) == 1 && h.type == CQ_ECHO && h.request_id == (uint32_t)(100 + i) && pl[0] == (uint8_t)i) ok++;
    }
    CHECK(ok == 50);                                         /* all replies, in order */
    RX_FREE(rx); close(fd);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_invalid_input_is_rejected_safely(void) {
    Srv s = srv_start("--per-worker 8 --worker-idle-ms 30000");
    NetClient witness;                                       /* a healthy client that must be unaffected throughout */
    CHECK(nc_start(&witness, s.port, "witness"));
    uint32_t worker_before = witness.worker_pid;
    struct { const char *name; bool hello_first; uint8_t type; uint8_t version; uint32_t plen; const char *payload; size_t plen_sent; int code; bool raw_http; } cases[] = {
        { "bad magic (HTTP request)", false, 0, 0, 0, NULL, 0, CQ_E_BAD_FRAME, true },
        { "unsupported version",      false, CQ_HELLO, 9, 1, "x", 1, CQ_E_UNSUPPORTED_VERSION, false },
        { "old v1 client (password)", false, CQ_HELLO, 1, 1, "x", 1, CQ_E_UNSUPPORTED_VERSION, false },
        { "unknown type 0",           false, 0, CQ_VERSION, 0, NULL, 0, CQ_E_BAD_TYPE, false },
        { "unknown type 99",          false, 99, CQ_VERSION, 0, NULL, 0, CQ_E_BAD_TYPE, false },
        { "oversized payload length", false, CQ_ECHO, CQ_VERSION, CQ_MAX_PAYLOAD + 1, NULL, 0, CQ_E_TOO_LARGE, false },
        { "huge payload length",      false, CQ_ECHO, CQ_VERSION, 0xFFFFFFF0u, NULL, 0, CQ_E_TOO_LARGE, false },
        { "empty HELLO name",         false, CQ_HELLO, CQ_VERSION, 0, NULL, 0, CQ_E_BAD_PAYLOAD, false },
        { "HELLO with control chars", false, CQ_HELLO, CQ_VERSION, 3, "a\x01z", 3, CQ_E_BAD_PAYLOAD, false },
        { "PING before HELLO",        false, CQ_PING, CQ_VERSION, 8, "12345678", 8, CQ_E_BAD_STATE, false },
        { "PING with wrong length",   true,  CQ_PING, CQ_VERSION, 3, "123", 3, CQ_E_BAD_PAYLOAD, false },
        { "duplicate HELLO",          true,  CQ_HELLO, CQ_VERSION, 2, "hi", 2, CQ_E_BAD_STATE, false },
        { "client sends WELCOME",     true,  CQ_WELCOME, CQ_VERSION, 12, "123456789012", 12, CQ_E_BAD_STATE, false },
        { "client sends ERROR",       true,  CQ_ERROR, CQ_VERSION, 2, "\0\1", 2, CQ_E_BAD_STATE, false },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        printf("    case: %s\n", cases[i].name);
        int fd = raw_connect(s.port);
        RX_INIT(rx);
        uint32_t mid;
        if (cases[i].hello_first) CHECK(hello_raw(fd, &rx, &mid));
        if (cases[i].raw_http) send_all(fd, "GET / HTTP/1.1\r\nHost: x\r\n\r\n", 28);
        else {
            uint8_t hdr[CQ_HDR_LEN];
            cq_header_encode(hdr, cases[i].type, 5, cases[i].plen);
            hdr[2] = cases[i].version ? cases[i].version : hdr[2];
            send_all(fd, hdr, sizeof(hdr));
            if (cases[i].plen_sent) send_all(fd, cases[i].payload, cases[i].plen_sent);
        }
        expect_error_then_close(fd, &rx, cases[i].code);
        RX_FREE(rx); close(fd);
    }
    /* client vanishes in the middle of a frame (twice: inside the header and inside the payload) */
    for (int cut = 0; cut < 2; cut++) {
        int fd = raw_connect(s.port);
        RX_INIT(rx);
        uint32_t mid;
        CHECK(hello_raw(fd, &rx, &mid));
        uint8_t frame[CQ_HDR_LEN + 50] = { 0 };
        size_t n = cq_encode_frame(frame, sizeof(frame), CQ_ECHO, 1, frame + CQ_HDR_LEN, 50);
        send_all(fd, frame, cut ? n - 10 : 6);
        close(fd);
        RX_FREE(rx);
    }
    /* random garbage from 60 connections (fixed seed: reproducible) */
    unsigned seed = 12345;
    for (int i = 0; i < 60; i++) {
        int fd = raw_connect(s.port);
        uint8_t junk[200];
        for (size_t k = 0; k < sizeof(junk); k++) { seed = seed * 1103515245u + 12345u; junk[k] = (uint8_t)(seed >> 16); }
        if (i % 3 == 0) { junk[0] = 0x43; junk[1] = 0x51; }  /* valid magic, random rest */
        send_all(fd, junk, 1 + (size_t)(i * 3 % 200));
        close(fd);
    }
    usleep(300000);
    uint8_t tok[8] = { 9 };
    uint32_t id = nc_send(&witness, CQ_PING, tok, 8);
    CHECK(id && nc_expect(&witness, CQ_PONG, id, tok, 8, 2000));    /* same connection, same worker process survived everything */
    pid_t kids[8]; int z;
    { int nk = children_of(s.pid, kids, 8, &z); bool alive = false; for (int k = 0; k < nk && k < 8; k++) if ((uint32_t)kids[k] == worker_before) alive = true; CHECK(alive && z == 0); }   /* the burst may have forked a 2nd worker; the first must still be alive */
    nc_close(&witness, true);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_many_clients_and_worker_distribution(void) {
    enum { PER = 4, WORKERS = 4, N = PER * WORKERS };
    Srv s = srv_start("--per-worker 4 --max-workers 4 --worker-idle-ms 600");
    static NetClient cl[N];
    int match[N]; uint32_t wpid[N];
    for (int i = 0; i < N; i++) {
        CHECK(nc_start(&cl[i], s.port, "p"));
        match[i] = (int)cl[i].match_id; wpid[i] = cl[i].worker_pid;
    }
    bool grouped = true;
    for (int i = 0; i < N; i++) if (match[i] != match[i - i % PER] || (i % PER == 0 && i && match[i] == match[i - 1])) grouped = false;
    if (!grouped) { printf("    match ids:"); for (int i = 0; i < N; i++) printf(" %d", match[i]); printf("\n"); }
    CHECK(grouped);                                          /* fill-first: clients 0-3 -> worker A, 4-7 -> B, ... */
    pid_t kids[16]; int z;
    CHECK(children_of(s.pid, kids, 16, &z) == WORKERS && z == 0);
    for (int i = 0; i < N; i++) {
        bool is_child = false;
        for (int k = 0; k < WORKERS; k++) if ((pid_t)wpid[i] == kids[k]) is_child = true;
        CHECK(is_child);
    }
    /* independent traffic: every client gets exactly its own bytes back */
    int ok = 0;
    for (int round = 0; round < 5; round++) {
        uint32_t ids[N]; char msg[N][32];
        for (int i = 0; i < N; i++) { snprintf(msg[i], sizeof(msg[i]), "client %d round %d", i, round); ids[i] = nc_send(&cl[i], CQ_ECHO, (const uint8_t *)msg[i], strlen(msg[i])); }
        for (int i = 0; i < N; i++) if (nc_expect(&cl[i], CQ_ECHO, ids[i], (const uint8_t *)msg[i], strlen(msg[i]), 3000)) ok++;
    }
    CHECK(ok == N * 5);
    /* capacity exhausted: the next client is refused with SERVER_FULL */
    int fd = raw_connect(s.port);
    RX_INIT(rx);
    CqHeader h; uint8_t pl[300];
    CHECK(recv_frame(fd, &rx, &h, pl, sizeof(pl), 3000) == 1 && h.type == CQ_ERROR && cq_get_u16(pl) == CQ_E_SERVER_FULL);
    RX_FREE(rx); close(fd);
    for (int i = 0; i < N; i++) nc_close(&cl[i], true);
    /* all clients left: idle workers are told to stop, exit, and are reaped (never a zombie) */
    int64_t deadline = cq_now_ms() + 6000;
    int max_z = 0, n;
    int64_t zombie_since = 0, longest_zombie_ms = 0;
    do {
        n = children_of(s.pid, kids, 16, &z);
        int64_t t = cq_now_ms();
        if (z > max_z) max_z = z;
        if (z > 0) { if (!zombie_since) zombie_since = t; if (t - zombie_since > longest_zombie_ms) longest_zombie_ms = t - zombie_since; } else zombie_since = 0;
        usleep(5000);
    } while (n > 0 && cq_now_ms() < deadline);
    CHECK(n == 0);
    printf("    idle workers reaped; zombies seen at once: %d, longest a zombie stayed: %lld ms\n", max_z, (long long)longest_zombie_ms);
    CHECK(longest_zombie_ms < 300);                          /* a worker is a zombie only between its exit and the supervisor's waitpid */
    CHECK(wait_children(s.pid, 0, 500));
    NetClient again;
    CHECK(nc_start(&again, s.port, "after") && again.match_id > (uint32_t)match[N - 1]);   /* a fresh worker is forked on demand */
    nc_close(&again, true);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_slow_client_does_not_block_others(void) {
    Srv s = srv_start("--per-worker 8 --worker-idle-ms 30000 --stall-ms 1500");
    NetClient fast;
    CHECK(nc_start(&fast, s.port, "fast"));
    /* slow client: tiny receive buffer, floods ECHO requests and never reads a single reply */
    int slow = socket(AF_INET, SOCK_STREAM, 0);
    int rcv = 2048;
    setsockopt(slow, SOL_SOCKET, SO_RCVBUF, &rcv, sizeof(rcv));
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)s.port) };
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    CHECK(connect(slow, (struct sockaddr *)&a, sizeof(a)) == 0);
    CHECK(send_frame(slow, CQ_HELLO, 1, "slow", 4));
    cq_set_nonblock(slow);
    static uint8_t chunk[CQ_MAX_PAYLOAD];
    memset(chunk, 'S', sizeof(chunk));
    static uint8_t frame[CQ_HDR_LEN + CQ_MAX_PAYLOAD];
    size_t flen = cq_encode_frame(frame, sizeof(frame), CQ_ECHO, 2, chunk, sizeof(chunk));
    size_t sent_total = 0;
    int64_t t_end = cq_now_ms() + 1200, worst = 0;
    int pings = 0;
    while (cq_now_ms() < t_end) {
        for (int i = 0; i < 6; i++) { ssize_t w = send(slow, frame, flen, MSG_NOSIGNAL | MSG_DONTWAIT); if (w > 0) sent_total += (size_t)w; }
        uint8_t tok[8] = { 7 };
        int64_t t0 = cq_now_ms();
        uint32_t id = nc_send(&fast, CQ_PING, tok, 8);
        if (!id || !nc_expect(&fast, CQ_PONG, id, tok, 8, 2000)) { CHECK(0); break; }
        int64_t rtt = cq_now_ms() - t0;
        if (rtt > worst) worst = rtt;
        pings++;
        usleep(20000);
    }
    printf("    slow client flooded %zu KB unread; fast client: %d pings, worst round trip %lld ms\n", sent_total / 1024, pings, (long long)worst);
    CHECK(sent_total > 256 * 1024 && pings >= 20);
    CHECK(worst < 150);                                      /* one stalled peer does not delay the others */
    /* After stall-ms with zero write progress the server drops the slow client (its socket closes). */
    bool dropped = false;
    int64_t until = cq_now_ms() + 6000;
    while (cq_now_ms() < until && !dropped) {
        uint8_t sink[4096];
        ssize_t r = recv(slow, sink, sizeof(sink), MSG_DONTWAIT);
        if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) dropped = true;
        else usleep(r > 0 ? 0 : 50000);
    }
    CHECK(dropped);
    close(slow);
    uint8_t tok[8] = { 1 };
    uint32_t id = nc_send(&fast, CQ_PING, tok, 8);
    CHECK(id && nc_expect(&fast, CQ_PONG, id, tok, 8, 2000));
    nc_close(&fast, true);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_backpressure_resumes_without_loss(void) {
    Srv s = srv_start("--per-worker 4 --worker-idle-ms 30000 --stall-ms 20000");
    int fd = raw_connect(s.port);
    RX_INIT(rx);
    uint32_t mid;
    CHECK(hello_raw(fd, &rx, &mid));
    enum { FRAMES = 60 };                                    /* 60 x 60000 bytes = 3.6 MB each way, far above CQ_SENDQ_HIGH */
    static uint8_t payload[60000];
    static uint8_t frame[CQ_HDR_LEN + sizeof(payload)];
    int sent = 0, got = 0, bad = 0;
    size_t off = 0, flen = 0;
    int64_t deadline = cq_now_ms() + 20000;
    cq_set_nonblock(fd);
    while (got < FRAMES && cq_now_ms() < deadline) {
        if (off == flen && sent < FRAMES) {                  /* prepare next frame: first byte identifies it */
            memset(payload, 'a' + sent % 26, sizeof(payload));
            flen = cq_encode_frame(frame, sizeof(frame), CQ_ECHO, (uint32_t)sent + 1, payload, sizeof(payload)); off = 0; sent++;
        }
        struct pollfd pf = { fd, POLLIN | (off < flen ? POLLOUT : 0), 0 };
        poll(&pf, 1, 200);
        if (pf.revents & POLLOUT) { ssize_t w = send(fd, frame + off, flen - off, MSG_NOSIGNAL); if (w > 0) off += (size_t)w; }
        if (pf.revents & POLLIN) {
            size_t added;
            inbuf_fill(&rx.in, fd, &added);
            CqHeader h; const uint8_t *pl;
            while (inbuf_next(&rx.in, &h, &pl) == CQ_PARSE_OK) {
                if (h.type != CQ_ECHO || h.request_id != (uint32_t)got + 1 || h.payload_len != sizeof(payload) || pl[0] != (uint8_t)('a' + got % 26) || pl[sizeof(payload) - 1] != pl[0]) bad++;
                inbuf_pop(&rx.in, &h);
                got++;
            }
        }
    }
    CHECK(got == FRAMES && bad == 0);
    printf("    %d/%d large echoes returned in order, %d corrupted\n", got, FRAMES, bad);
    RX_FREE(rx); close(fd);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_connection_churn_does_not_leak_descriptors(void) {
    Srv s = srv_start("--per-worker 64 --worker-idle-ms 60000");
    NetClient first;
    CHECK(nc_start(&first, s.port, "anchor"));              /* keeps the worker alive and gives us its pid */
    pid_t worker = (pid_t)first.worker_pid;
    for (int i = 0; i < 10; i++) { NetClient c; if (nc_start(&c, s.port, "warm")) nc_close(&c, true); }
    usleep(200000);
    int base_srv = fd_count(s.pid), base_wrk = fd_count(worker);
    for (int i = 0; i < 300; i++) {
        NetClient c;
        if (!nc_start(&c, s.port, "churn")) { CHECK(0); break; }
        uint8_t tok[8] = { (uint8_t)i };
        uint32_t id = nc_send(&c, CQ_PING, tok, 8);
        if (!nc_expect(&c, CQ_PONG, id, tok, 8, 2000)) CHECK(0);
        nc_close(&c, i % 2 == 0);                            /* alternate polite DISCONNECT and plain close */
    }
    for (int i = 0; i < 60; i++) {                           /* abrupt resets (RST) */
        int fd = raw_connect(s.port);
        struct linger lg = { 1, 0 };
        setsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg));
        if (i % 2) send_frame(fd, CQ_HELLO, 1, "rst", 3);
        close(fd);
    }
    usleep(500000);
    int end_srv = fd_count(s.pid), end_wrk = fd_count(worker);
    printf("    descriptors: supervisor %d -> %d, worker %d -> %d after 360 connections\n", base_srv, end_srv, base_wrk, end_wrk);
    CHECK(end_srv == base_srv && end_wrk == base_wrk);
    pid_t kids[4]; int z;
    CHECK(children_of(s.pid, kids, 4, &z) == 1 && z == 0 && kids[0] == worker);
    uint8_t tok[8] = { 3 };
    uint32_t id = nc_send(&first, CQ_PING, tok, 8);
    CHECK(id && nc_expect(&first, CQ_PONG, id, tok, 8, 2000));
    nc_close(&first, true);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_worker_crash_is_isolated(void) {
    Srv s = srv_start("--per-worker 2 --max-workers 4 --worker-idle-ms 30000");
    NetClient a1, a2, b1;
    CHECK(nc_start(&a1, s.port, "a1") && nc_start(&a2, s.port, "a2") && nc_start(&b1, s.port, "b1"));
    CHECK(a1.worker_pid == a2.worker_pid && a1.worker_pid != b1.worker_pid);
    kill((pid_t)a1.worker_pid, SIGKILL);                    /* simulate a crashing match worker */
    NcEvent *e;
    CHECK(nc_wait_event(&a1, &e, 3000) == -1 && a1.state == NC_CLOSED);   /* its clients see the connection end */
    CHECK(nc_wait_event(&a2, &e, 3000) == -1 && a2.state == NC_CLOSED);
    CHECK(wait_children(s.pid, 1, 3000));                   /* dead worker reaped, the other one alive */
    pid_t kids[4]; int z;
    children_of(s.pid, kids, 4, &z);
    CHECK(z == 0 && (uint32_t)kids[0] == b1.worker_pid);
    uint8_t tok[8] = { 4 };
    uint32_t id = nc_send(&b1, CQ_PING, tok, 8);
    CHECK(id && nc_expect(&b1, CQ_PONG, id, tok, 8, 2000)); /* other match untouched */
    NetClient n1;
    CHECK(nc_start(&n1, s.port, "new") && n1.worker_pid != a1.worker_pid);   /* server still accepts and assigns */
    nc_close(&n1, true); nc_close(&b1, true); nc_close(&a1, false); nc_close(&a2, false);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_graceful_shutdown(void) {
    for (int round = 0; round < 2; round++) {
        int sig = round ? SIGINT : SIGTERM;
        Srv s = srv_start("--per-worker 2 --max-workers 4 --worker-idle-ms 30000");
        NetClient c[3];
        for (int i = 0; i < 3; i++) CHECK(nc_start(&c[i], s.port, "x"));
        pid_t kids[8]; int z;
        int nk = children_of(s.pid, kids, 8, &z);
        CHECK(nk == 2);
        int status = srv_stop(&s, sig, 5000);
        CHECK(status == 0);                                  /* exits by itself with code 0 */
        for (int i = 0; i < 3; i++) {
            NcEvent *e; bool saw_bye = false;
            while (nc_wait_event(&c[i], &e, 2000) == 1) { if (e->type == CQ_DISCONNECT && e->plen >= 6) saw_bye = true; nc_event_free(e); }
            CHECK(saw_bye && c[i].state == NC_CLOSED);       /* told why, then closed */
            nc_close(&c[i], false);
        }
        bool all_gone = true;
        for (int i = 0; i < nk; i++) { usleep(50000); if (kill(kids[i], 0) == 0) { all_gone = false; } }
        CHECK(all_gone);                                     /* no orphaned worker */
        CHECK(raw_connect(s.port) < 0);                      /* listener closed */
        printf("    signal %d: server exit status %d, %d worker(s) gone\n", sig, status, nk);
    }
}

static void test_handshake_and_idle_timeouts(void) {
    Srv s = srv_start("--handshake-ms 500 --idle-ms 1200 --worker-idle-ms 30000");
    int fd = raw_connect(s.port);                            /* connects and says nothing */
    RX_INIT(rx);
    int64_t t0 = cq_now_ms();
    expect_error_then_close(fd, &rx, CQ_E_TIMEOUT);
    int64_t took = cq_now_ms() - t0;
    CHECK(took >= 400 && took < 2500);
    RX_FREE(rx); close(fd);
    NetClient c;
    CHECK(nc_start(&c, s.port, "quiet"));
    NcEvent *e = NULL;
    int r = nc_wait_event(&c, &e, 4000);                     /* then falls silent after the handshake */
    CHECK(r == 1 && e->type == CQ_ERROR && cq_get_u16(e->payload) == CQ_E_TIMEOUT);
    nc_event_free(e);
    nc_close(&c, false);
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
}

static void test_connect_failure_and_server_disconnect(void) {
    NetClient c;
    Srv s = srv_start("--worker-idle-ms 30000");
    int dead_port = s.port;
    CHECK(srv_stop(&s, SIGTERM, 5000) == 0);
    CHECK(nc_connect(&c, "127.0.0.1", (uint16_t)dead_port, "x", 2000) == 0);   /* non-blocking: failure shows up later */
    NcEvent *e;
    CHECK(nc_wait_event(&c, &e, 3000) == -1 && c.state == NC_CLOSED && strstr(c.error, "connect failed"));
    printf("    refused connection reported as: \"%s\"\n", c.error);
    nc_close(&c, false);
    CHECK(nc_connect(&c, "not-an-ip", 1, "x", 100) == -1);
}

int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];                        /* run only tests whose name contains argv[1] */
    signal(SIGPIPE, SIG_IGN);
    RUN(test_connect_failure_and_server_disconnect);
    RUN(test_single_client_basic);
    RUN(test_fragmented_and_coalesced_frames);
    RUN(test_invalid_input_is_rejected_safely);
    RUN(test_many_clients_and_worker_distribution);
    RUN(test_slow_client_does_not_block_others);
    RUN(test_backpressure_resumes_without_loss);
    RUN(test_connection_churn_does_not_leak_descriptors);
    RUN(test_worker_crash_is_isolated);
    RUN(test_graceful_shutdown);
    RUN(test_handshake_and_idle_timeouts);
    TEST_END();
}
