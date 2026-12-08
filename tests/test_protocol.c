/* Protocol + buffer unit tests (no server needed). */
#include "check.h"
#include "conquest/netbuf.h"
#include "conquest/netutil.h"
#include "conquest/protocol.h"
#include <errno.h>
#include <signal.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void test_header_wire_format(void) {
    uint8_t h[CQ_HDR_LEN];
    cq_header_encode(h, CQ_ECHO, 0x01020304u, 0x0A0B0C0Du);
    const uint8_t want[CQ_HDR_LEN] = { 0x43, 0x51, CQ_VERSION, CQ_ECHO, 1, 2, 3, 4, 0x0A, 0x0B, 0x0C, 0x0D };   /* big-endian */
    CHECK(memcmp(h, want, CQ_HDR_LEN) == 0);
    CqHeader d;
    cq_header_encode(h, CQ_PING, 77, 8);
    CHECK(cq_header_decode(h, CQ_HDR_LEN, &d) == CQ_PARSE_OK);
    CHECK(d.type == CQ_PING && d.request_id == 77 && d.payload_len == 8 && d.version == CQ_VERSION);
}

static void test_header_errors(void) {
    uint8_t h[CQ_HDR_LEN];
    CqHeader d;
    cq_header_encode(h, CQ_PING, 1, 8);
    for (size_t n = 0; n < CQ_HDR_LEN; n++) CHECK(cq_header_decode(h, n, &d) == CQ_PARSE_NEED_MORE);   /* every truncation */
    h[0] = 'G'; CHECK(cq_header_decode(h, 1, &d) == CQ_PARSE_BAD_MAGIC);                                 /* "GET / HTTP" */
    cq_header_encode(h, CQ_PING, 1, 8); h[1] = 0; CHECK(cq_header_decode(h, 2, &d) == CQ_PARSE_BAD_MAGIC);
    cq_header_encode(h, CQ_PING, 1, 8); h[2] = 9; CHECK(cq_header_decode(h, CQ_HDR_LEN, &d) == CQ_PARSE_BAD_VERSION);
    cq_header_encode(h, 0, 1, 8); CHECK(cq_header_decode(h, CQ_HDR_LEN, &d) == CQ_PARSE_BAD_TYPE);
    cq_header_encode(h, 99, 1, 8); CHECK(cq_header_decode(h, 4, &d) == CQ_PARSE_BAD_TYPE);               /* rejected before the full header */
    cq_header_encode(h, CQ_ECHO, 1, CQ_MAX_PAYLOAD); CHECK(cq_header_decode(h, CQ_HDR_LEN, &d) == CQ_PARSE_OK);
    cq_header_encode(h, CQ_ECHO, 1, CQ_MAX_PAYLOAD + 1); CHECK(cq_header_decode(h, CQ_HDR_LEN, &d) == CQ_PARSE_TOO_LARGE);
    cq_header_encode(h, CQ_ECHO, 1, 0xFFFFFFFFu); CHECK(cq_header_decode(h, CQ_HDR_LEN, &d) == CQ_PARSE_TOO_LARGE);
    CHECK(cq_error_for_parse(CQ_PARSE_TOO_LARGE) == CQ_E_TOO_LARGE && cq_error_for_parse(CQ_PARSE_BAD_MAGIC) == CQ_E_BAD_FRAME);
}

static void test_payload_validation(void) {
    uint8_t buf[CQ_MAX_PAYLOAD + 1];
    memset(buf, 'a', sizeof(buf));
    CHECK(cq_payload_valid(CQ_HELLO, (const uint8_t *)"alice", 5));
    CHECK(!cq_payload_valid(CQ_HELLO, buf, 0));
    CHECK(cq_payload_valid(CQ_HELLO, buf, CQ_NAME_MAX));
    CHECK(!cq_payload_valid(CQ_HELLO, buf, CQ_NAME_MAX + 1));
    CHECK(!cq_payload_valid(CQ_HELLO, (const uint8_t *)"bad\nname", 8));                               /* control character */
    CHECK(cq_payload_valid(CQ_PING, buf, 8) && !cq_payload_valid(CQ_PING, buf, 7) && !cq_payload_valid(CQ_PONG, buf, 9));
    CHECK(cq_payload_valid(CQ_WELCOME, buf, CQ_WELCOME_LEN) && !cq_payload_valid(CQ_WELCOME, buf, 11));
    CHECK(cq_payload_valid(CQ_ECHO, buf, 0) && cq_payload_valid(CQ_ECHO, buf, CQ_MAX_PAYLOAD) && !cq_payload_valid(CQ_ECHO, buf, CQ_MAX_PAYLOAD + 1));
    CHECK(!cq_payload_valid(CQ_ERROR, buf, 1) && cq_payload_valid(CQ_ERROR, buf, 2));
    CHECK(cq_payload_valid(CQ_DISCONNECT, buf, 0) && !cq_payload_valid(CQ_DISCONNECT, buf, CQ_DISCONNECT_MAX + 1));
    CHECK(!cq_payload_valid(0, buf, 0) && !cq_payload_valid(200, buf, 0));
}

static void test_payload_codecs(void) {
    uint8_t w[CQ_WELCOME_LEN];
    uint32_t s, m, p;
    cq_welcome_pack(w, 7, 3, 4242);
    cq_welcome_unpack(w, &s, &m, &p);
    CHECK(s == 7 && m == 3 && p == 4242);
    uint8_t e[2 + CQ_ERROR_TEXT_MAX];
    size_t n = cq_error_pack(e, sizeof(e), CQ_E_TOO_LARGE, "too big");
    CHECK(n == 2 + 7 && cq_get_u16(e) == CQ_E_TOO_LARGE && memcmp(e + 2, "too big", 7) == 0);
    CHECK(cq_error_pack(e, 3, 1, "toolong") == 0);
}

/* Build N frames with distinct payloads into one flat stream. */
static size_t build_stream(uint8_t *out, size_t cap, int nframes) {
    size_t off = 0;
    for (int i = 0; i < nframes; i++) {
        uint8_t payload[200];
        size_t plen = (size_t)(i * 37 % 150);                 /* includes 0-length payloads */
        for (size_t k = 0; k < plen; k++) payload[k] = (uint8_t)(i + k);
        size_t n = cq_encode_frame(out + off, cap - off, CQ_ECHO, (uint32_t)i + 1, payload, plen);
        CHECK(n > 0);
        off += n;
    }
    return off;
}

static int drain_and_verify(InBuf *b, int expect_from) {
    int got = 0;
    CqHeader h; const uint8_t *pl;
    while (inbuf_next(b, &h, &pl) == CQ_PARSE_OK) {
        int i = expect_from + got;
        CHECK(h.request_id == (uint32_t)i + 1 && h.payload_len == (uint32_t)(i * 37 % 150));
        for (uint32_t k = 0; k < h.payload_len; k++) if (pl[k] != (uint8_t)(i + k)) { CHECK(0); break; }
        inbuf_pop(b, &h);
        got++;
    }
    return got;
}

static void test_fragmented_stream(void) {
    static uint8_t stream[64 * 1024];
    size_t total = build_stream(stream, sizeof(stream), 40);
    InBuf b; CHECK(inbuf_init(&b));
    int got = 0;
    for (size_t i = 0; i < total; i++) { inbuf_append(&b, stream + i, 1); got += drain_and_verify(&b, got); }   /* one byte per "recv" */
    CHECK(got == 40 && inbuf_len(&b) == 0);
    /* odd chunk sizes crossing header/payload boundaries */
    got = 0;
    for (size_t i = 0, step = 1; i < total; i += step, step = step % 13 + 1) {
        size_t n = total - i < step ? total - i : step;
        inbuf_append(&b, stream + i, n);
        got += drain_and_verify(&b, got);
    }
    CHECK(got == 40);
    inbuf_free(&b);
}

static void test_coalesced_stream(void) {
    static uint8_t stream[64 * 1024];
    size_t total = build_stream(stream, sizeof(stream), 40);
    InBuf b; CHECK(inbuf_init(&b));
    CHECK(inbuf_append(&b, stream, total) == total);          /* everything in a single recv */
    CHECK(drain_and_verify(&b, 0) == 40 && inbuf_len(&b) == 0);
    /* frames + a truncated trailing frame: the remainder must be kept intact */
    inbuf_append(&b, stream, total - 5);
    int got = drain_and_verify(&b, 0);
    CHECK(got == 39 && inbuf_len(&b) > 0);
    inbuf_append(&b, stream + total - 5, 5);
    CHECK(drain_and_verify(&b, 39) == 1);
    inbuf_free(&b);
}

static void test_corrupt_stream(void) {
    InBuf b; CHECK(inbuf_init(&b));
    CqHeader h; const uint8_t *pl;
    inbuf_append(&b, (const uint8_t *)"GET / HTTP/1.1\r\n", 16);
    CHECK(inbuf_next(&b, &h, &pl) == CQ_PARSE_BAD_MAGIC);
    inbuf_free(&b); CHECK(inbuf_init(&b));
    uint8_t hdr[CQ_HDR_LEN];
    cq_header_encode(hdr, CQ_ECHO, 1, CQ_MAX_PAYLOAD + 1);
    inbuf_append(&b, hdr, CQ_HDR_LEN);                         /* oversize is detected with only the header buffered */
    CHECK(inbuf_next(&b, &h, &pl) == CQ_PARSE_TOO_LARGE);
    inbuf_free(&b);
}

static void test_eof_in_the_middle_of_a_frame(void) {
    int sv[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    uint8_t frame[CQ_HDR_LEN + 10];
    uint8_t pl[10] = { 0 };
    cq_encode_frame(frame, sizeof(frame), CQ_ECHO, 1, pl, sizeof(pl));
    CHECK(write(sv[0], frame, 15) == 15);                      /* header + 3 payload bytes, then the peer vanishes */
    close(sv[0]);
    InBuf b; CHECK(inbuf_init(&b));
    size_t added;
    CHECK(inbuf_fill(&b, sv[1], &added) == IO_OK && added == 15);
    CqHeader h; const uint8_t *p;
    CHECK(inbuf_next(&b, &h, &p) == CQ_PARSE_NEED_MORE);
    CHECK(inbuf_fill(&b, sv[1], &added) == IO_EOF);
    CHECK(inbuf_len(&b) == 15);                                /* the caller can tell "closed mid-frame" from "closed cleanly" */
    inbuf_free(&b); close(sv[1]);
}

/* writev() with a tiny socket buffer: partial vectored writes must resume at the exact byte. */
static void test_outq_partial_writev(void) {
    int sv[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    cq_set_nonblock(sv[0]); cq_set_nonblock(sv[1]);
    int small = 2048;
    setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, &small, sizeof(small));
    OutQ q; outq_init(&q);
    enum { N = 30 };
    for (int i = 0; i < N; i++) {
        uint8_t payload[3000];
        size_t plen = (size_t)(i * 211 % 3000);
        for (size_t k = 0; k < plen; k++) payload[k] = (uint8_t)(i * 7 + k);
        CHECK(outq_push(&q, CQ_ECHO, (uint32_t)i + 1, payload, plen));
    }
    InBuf rx; CHECK(inbuf_init(&rx));
    int got = 0, again = 0, rounds = 0;
    while ((q.count || got < N) && rounds++ < 100000) {
        size_t w;
        IoStatus st = outq_flush(&q, sv[0], &w);
        CHECK(st == IO_OK || st == IO_AGAIN);
        if (st == IO_AGAIN) again++;
        size_t added;
        while (inbuf_fill(&rx, sv[1], &added) == IO_OK) {
            CqHeader h; const uint8_t *pl;
            while (inbuf_next(&rx, &h, &pl) == CQ_PARSE_OK) {
                int i = got;
                size_t want = (size_t)(i * 211 % 3000);
                CHECK(h.request_id == (uint32_t)i + 1 && h.payload_len == want);
                for (size_t k = 0; k < want; k++) if (pl[k] != (uint8_t)(i * 7 + k)) { CHECK(0); break; }
                inbuf_pop(&rx, &h);
                got++;
            }
        }
    }
    CHECK(got == N && q.count == 0 && q.bytes == 0);
    CHECK(again > 0);                                          /* the partial-write path really ran */
    outq_free(&q); inbuf_free(&rx); close(sv[0]); close(sv[1]);
}

static void test_outq_cap_and_epipe(void) {
    OutQ q; outq_init(&q);
    static uint8_t big[CQ_MAX_PAYLOAD];
    int pushed = 0;
    while (outq_push(&q, CQ_ECHO, 1, big, sizeof(big))) pushed++;
    CHECK(pushed == (int)(CQ_SENDQ_MAX / (CQ_MAX_PAYLOAD + CQ_HDR_LEN)));
    CHECK(q.bytes <= CQ_SENDQ_MAX);
    int sv[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    close(sv[1]);
    cq_ignore_sigpipe();
    size_t w;
    CHECK(outq_flush(&q, sv[0], &w) == IO_ERROR && errno == EPIPE);   /* closed peer: error, not a crash */
    outq_free(&q); close(sv[0]);
}

static volatile sig_atomic_t g_alarms;
static void on_alarm(int sig) { (void)sig; g_alarms++; }

/* A blocking read interrupted by signals (no SA_RESTART) must be retried, not reported as an error. */
static void test_inbuf_fill_retries_on_eintr(void) {
    int sv[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    struct sigaction sa, old;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_alarm;
    sigemptyset(&sa.sa_mask);                                 /* sa_flags = 0: no SA_RESTART, so read() really returns EINTR */
    sigaction(SIGALRM, &sa, &old);
    pid_t pid = fork();
    if (pid == 0) {
        usleep(120000);
        uint8_t f[CQ_HDR_LEN + 3];
        size_t n = cq_encode_frame(f, sizeof(f), CQ_ECHO, 7, (const uint8_t *)"abc", 3);
        ssize_t r = write(sv[1], f, n); (void)r;
        _exit(0);
    }
    struct itimerval it = { { 0, 5000 }, { 0, 5000 } };
    g_alarms = 0;
    setitimer(ITIMER_REAL, &it, NULL);
    InBuf b; CHECK(inbuf_init(&b));
    size_t added = 0;
    IoStatus st = inbuf_fill(&b, sv[0], &added);
    struct itimerval off = { { 0, 0 }, { 0, 0 } };
    setitimer(ITIMER_REAL, &off, NULL);
    sigaction(SIGALRM, &old, NULL);
    CHECK(st == IO_OK && added == CQ_HDR_LEN + 3);
    CHECK(g_alarms >= 3);                                     /* the read was interrupted several times and still succeeded */
    printf("    (read interrupted by %d SIGALRM, then returned the frame)\n", (int)g_alarms);
    waitpid(pid, NULL, 0);
    inbuf_free(&b);
    close(sv[0]); close(sv[1]);
}

int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];                        /* run only tests whose name contains argv[1] */
    RUN(test_header_wire_format);
    RUN(test_header_errors);
    RUN(test_payload_validation);
    RUN(test_payload_codecs);
    RUN(test_fragmented_stream);
    RUN(test_coalesced_stream);
    RUN(test_corrupt_stream);
    RUN(test_eof_in_the_middle_of_a_frame);
    RUN(test_outq_partial_writev);
    RUN(test_outq_cap_and_epipe);
    RUN(test_inbuf_fill_retries_on_eintr);
    TEST_END();
}
