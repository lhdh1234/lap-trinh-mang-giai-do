/* Network demo: connects to cq_server, speaks the protocol and prints every server frame.
 * Independent of the ncurses UI; also usable from scripts:  printf 'ping\necho hi\n' | cq_client */
#include "conquest/netclient.h"
#include "conquest/netutil.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void print_event(const NcEvent *e, int64_t now) {
    switch (e->type) {
    case CQ_WELCOME: {
        uint32_t s, m, p;
        cq_welcome_unpack(e->payload, &s, &m, &p);
        printf("[WELCOME] session=%u match=%u worker_pid=%u\n", s, m, p);
        break;
    }
    case CQ_PONG: {
        int64_t sent = 0;
        for (int i = 0; i < 8; i++) sent = (sent << 8) | e->payload[i];
        printf("[PONG]    req=%u rtt=%lld ms\n", e->request_id, (long long)(now - sent));
        break;
    }
    case CQ_ECHO:       printf("[ECHO]    req=%u \"%.*s\"\n", e->request_id, (int)e->plen, e->payload); break;
    case CQ_ERROR:      printf("[ERROR]   code=%u %.*s\n", cq_get_u16(e->payload), (int)e->plen - 2, e->payload + 2); break;
    case CQ_DISCONNECT: printf("[BYE]     server: %.*s\n", (int)e->plen, e->payload); break;
    default:            printf("[?]       type %u\n", e->type);
    }
    fflush(stdout);
}

int main(int argc, char **argv) {
    const char *host = "127.0.0.1", *name = "demo";
    int port = CQ_DEFAULT_PORT;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--host")) host = argv[i + 1];
        else if (!strcmp(argv[i], "--port")) port = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--name")) name = argv[i + 1];
        else { fprintf(stderr, "usage: %s [--host IP] [--port N] [--name NAME]\n", argv[0]); return 2; }
    }
    NetClient c;
    if (nc_connect(&c, host, (uint16_t)port, name, 5000) < 0) { fprintf(stderr, "connect to %s:%d failed: %s\n", host, port, strerror(errno)); return 1; }
    puts("commands: ping | echo <text> | quit");

    bool stdin_open = true;
    int pending = 0;                       /* requests sent, reply not yet seen */
    int64_t eof_at = 0;
    char line[512];
    size_t ll = 0;
    int rc = 0;
    for (;;) {
        struct pollfd p[2] = { { nc_fd(&c), nc_events(&c), 0 }, { stdin_open ? STDIN_FILENO : -1, POLLIN, 0 } };
        int n = poll(p, 2, 200);
        if (n < 0 && errno != EINTR) break;
        nc_pump(&c, n > 0 ? p[0].revents : 0);
        NcEvent *e;
        while ((e = nc_next_event(&c)) != NULL) {
            print_event(e, cq_now_ms());
            if (e->type == CQ_PONG || e->type == CQ_ECHO) pending--;
            nc_event_free(e);
        }
        if (c.state == NC_CLOSED) { printf("[closed]  %s\n", c.error); rc = c.error[0] && strstr(c.error, "server closed") ? 0 : 1; break; }
        if (n > 0 && (p[1].revents & (POLLIN | POLLHUP)) && stdin_open) {
            char buf[256];
            ssize_t r = read(STDIN_FILENO, buf, sizeof(buf));
            if (r <= 0) { stdin_open = false; eof_at = cq_now_ms(); }
            for (ssize_t i = 0; i < r; i++) {
                if (buf[i] != '\n') { if (ll + 1 < sizeof(line)) line[ll++] = buf[i]; continue; }
                line[ll] = 0; ll = 0;
                if (!strcmp(line, "quit")) { nc_close(&c, true); puts("bye"); return 0; }
                else if (!strcmp(line, "ping")) {
                    uint8_t tok[8]; int64_t t = cq_now_ms();
                    for (int k = 7; k >= 0; k--) { tok[k] = (uint8_t)(t & 0xff); t >>= 8; }
                    if (nc_send(&c, CQ_PING, tok, 8)) pending++;
                } else if (!strncmp(line, "echo ", 5)) { if (nc_send(&c, CQ_ECHO, (const uint8_t *)line + 5, strlen(line + 5))) pending++; }
                else if (*line) puts("commands: ping | echo <text> | quit");
            }
        }
        if (!stdin_open && (pending <= 0 || cq_now_ms() - eof_at > 2000)) break;   /* scripted use: wait for the replies, then leave */
    }
    nc_close(&c, true);
    return rc;
}
