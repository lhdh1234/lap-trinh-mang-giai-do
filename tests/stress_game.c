/* Phase 6: đo hiệu năng GAMEPLAY (không phải Echo): nhiều trận 3 đội x 3 người chạy song song trên server thật, mọi người di chuyển liên tục.
 * Đo độ trễ lệnh (gửi -> MOVE_RESULT), độ trễ phát tán (gửi -> người cùng trận thấy vị trí mới), CPU/RAM/fd/traffic/zombie/lỗi.
 * Dùng: build/stress_game [số_client ...]   (mặc định 9 45 99; STRESS_SECONDS = thời lượng mỗi mức, mặc định 12) */
#include "net_harness.h"
#include <stdlib.h>
__attribute__((unused)) static void keep_check_vars(void) { g_checks = g_failed = 0; g_filter = NULL; }

#define MAXC 400
static Client *g_c[MAXC];
static int g_n;
static int cmp64(const void *a, const void *b) { int64_t x = *(const int64_t *)a, y = *(const int64_t *)b; return x < y ? -1 : x > y; }
static int64_t pct(int64_t *v, int n, int p) { if (!n) return 0; qsort(v, (size_t)n, sizeof(*v), cmp64); return v[(int64_t)(n - 1) * p / 100]; }

typedef struct { long ticks; long rss_kb; unsigned long long io; } Proc;
static Proc proc_read(pid_t pid) {
    Proc p = { 0, 0, 0 };
    char path[64], buf[1024];
    snprintf(path, sizeof(path), "/proc/%d/stat", (int)pid);
    FILE *f = fopen(path, "r");
    if (f) { size_t r = fread(buf, 1, sizeof(buf) - 1, f); fclose(f); buf[r] = 0; char *rp = strrchr(buf, ')'); long ut = 0, st = 0; if (rp && sscanf(rp + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %ld %ld", &ut, &st) == 2) p.ticks = ut + st; }
    snprintf(path, sizeof(path), "/proc/%d/statm", (int)pid);
    f = fopen(path, "r");
    if (f) { long a = 0, b = 0; if (fscanf(f, "%ld %ld", &a, &b) == 2) p.rss_kb = b * (sysconf(_SC_PAGESIZE) / 1024); fclose(f); }
    snprintf(path, sizeof(path), "/proc/%d/io", (int)pid);
    f = fopen(path, "r");
    if (f) { char k[32]; unsigned long long v; while (fscanf(f, "%31s %llu", k, &v) == 2) if (!strcmp(k, "rchar:") || !strcmp(k, "wchar:")) p.io += v; fclose(f); }
    return p;
}
static Proc server_total(Srv *s, int *nproc) {
    pid_t all[64]; int n = 0;
    all[n++] = s->pid;
    pid_t kids[48]; int k = children_of(s->pid, kids, 48, NULL);
    for (int i = 0; i < k && i < 48; i++) {
        all[n++] = kids[i];
        pid_t g[48]; int gk = children_of(kids[i], g, 48, NULL);
        for (int j = 0; j < gk && j < 48 && n < 64; j++) all[n++] = g[j];
    }
    Proc t = { 0, 0, 0 };
    for (int i = 0; i < n; i++) { Proc p = proc_read(all[i]); t.ticks += p.ticks; t.rss_kb += p.rss_kb; t.io += p.io; }
    if (nproc) *nproc = n;
    return t;
}
static void pump_all(int ms) {
    struct pollfd pf[MAXC];
    for (int i = 0; i < g_n; i++) pf[i] = (struct pollfd){ g_c[i]->closed ? -1 : cl_fd(g_c[i]), g_c[i]->closed ? 0 : cl_events(g_c[i]), 0 };
    poll(pf, (nfds_t)g_n, ms);
    for (int i = 0; i < g_n; i++) if (!g_c[i]->closed) { cl_pump(g_c[i], pf[i].revents); cl_service(g_c[i]); }
}

typedef struct { uint32_t req; int64_t sent; int tx, ty; int obs; int64_t probe_at; int px, py; bool probing; int dir; } St;

static int run_level(int clients) {
    int matches = (clients + 8) / 9;
    int secs = getenv("STRESS_SECONDS") ? atoi(getenv("STRESS_SECONDS")) : 12;
    char args[256];
    snprintf(args, sizeof(args), "--tick-ms 1000 --match-ms %d --move-cooldown-ms 0 --max-workers 64 --max-clients 600 --register-limit 100000 --auth-fail-limit 100000 --worker-idle-ms 30000", (secs + 40) * 1000);
    Srv s = srv_start(args);
    if (!s.port) { printf("  không khởi động được server\n"); return 1; }
    g_n = 0;
    int per[16], grp_start[64], teams9[9] = { 1, 1, 1, 2, 2, 2, 3, 3, 3 };
    (void)per;
    int64_t t_setup = cq_now_ms();
    for (int m = 0; m < matches; m++) {
        int n = clients - m * 9 < 9 ? clients - m * 9 : 9;
        if (n < 2) break;
        int tm[9];
        for (int i = 0; i < n; i++) tm[i] = n == 9 ? teams9[i] : (i % 3) + 1;
        char pre[16], room[24];
        snprintf(pre, sizeof(pre), "s%dm%d_", clients, m); snprintf(room, sizeof(room), "R%d_%d", clients, m);
        grp_start[m] = g_n;
        make_room(&s, g_c + g_n, n, pre, room, tm, true);
        g_n += n;
    }
    for (int m = 0; m < matches; m++) { int b = grp_start[m], e = (m + 1 < matches ? grp_start[m + 1] : g_n); call(g_c[b], cl_start_match(g_c[b])); (void)e; }
    int64_t dl = cq_now_ms() + 20000;
    for (;;) { int ok = 1; for (int i = 0; i < g_n; i++) if (!(g_c[i]->match_started && g_c[i]->have_snapshot)) ok = 0; if (ok || cq_now_ms() > dl) { if (!ok) printf("  CẢNH BÁO: không phải client nào cũng vào trận\n"); break; } pump_all(30); }
    printf("  thiết lập %d client / %d trận: %lld ms\n", g_n, matches, (long long)(cq_now_ms() - t_setup));
    pid_t lob = lobby_pid(&s);
    int nproc0 = 0;
    Proc p0 = server_total(&s, &nproc0);
    int fd_sup0 = fd_count(s.pid);
    static St st[MAXC];
    memset(st, 0, sizeof(st));
    static int64_t cmd[MAXC * 400], bc[MAXC * 400];
    int ncmd = 0, nbc = 0, sent = 0, rejected = 0, errors = 0, closed = 0, gaps = 0, lost = 0;
    for (int i = 0; i < g_n; i++) { st[i].dir = 1; st[i].obs = -1; }
    for (int m = 0; m < matches; m++) { int b = grp_start[m], e = (m + 1 < matches ? grp_start[m + 1] : g_n); for (int i = b; i < e; i++) st[i].obs = i + 1 < e ? i + 1 : b; }
    int64_t t0 = cq_now_ms(), end = t0 + secs * 1000, next_send = t0;
    while (cq_now_ms() < end) {
        int64_t now = cq_now_ms();
        if (now >= next_send) {                                                     /* mỗi client ~10 lệnh/giây, nhịp đều (không dồn cục) */
            next_send += 100;
            for (int i = 0; i < g_n; i++) {
                if (g_c[i]->closed || st[i].req) continue;
                const GpPlayer *me = cl_game_player(g_c[i], g_c[i]->user_id);
                if (!me) continue;
                int nx = me->x + st[i].dir, ny = me->y;
                if (!gm_in_bounds(nx, ny)) { st[i].dir = -st[i].dir; nx = me->x + st[i].dir; }
                st[i].req = cl_move(g_c[i], nx, ny); st[i].sent = now; st[i].tx = nx; st[i].ty = ny; sent++;
            }
        }
        pump_all(5);
        now = cq_now_ms();
        for (int i = 0; i < g_n; i++) {
            Client *c = g_c[i];
            if (c->closed) continue;
            if (st[i].req && c->reply_req == st[i].req) {
                if (c->reply_type == CQ_MOVE_RESULT) {
                    cmd[ncmd++ % (MAXC * 400)] = now - st[i].sent;
                    if (!st[i].probing && st[i].obs >= 0 && st[i].obs != i) { st[i].probing = true; st[i].probe_at = st[i].sent; st[i].px = st[i].tx; st[i].py = st[i].ty; }
                } else if (c->reply_type == CQ_ERROR) { if (c->error_code == CQ_E_RATE_LIMITED || c->error_code == CQ_E_INVALID_INPUT) rejected++; else errors++; st[i].dir = -st[i].dir; }
                st[i].req = 0;
            } else if (st[i].req && now - st[i].sent > 5000) { lost++; st[i].req = 0; }
            if (st[i].probing) {
                const GpPlayer *q = cl_game_player(g_c[st[i].obs], c->user_id);
                if (q && q->x == st[i].px && q->y == st[i].py) { bc[nbc++ % (MAXC * 400)] = now - st[i].probe_at; st[i].probing = false; }
                else if (now - st[i].probe_at > 3000) { st[i].probing = false; lost++; }
            }
        }
    }
    int64_t elapsed = cq_now_ms() - t0;
    int nproc1 = 0;
    Proc p1 = server_total(&s, &nproc1);
    int fd_sup1 = fd_count(s.pid), fd_lob1 = lob ? fd_count(lob) : -1;
    for (int i = 0; i < g_n; i++) { closed += g_c[i]->closed; gaps += (int)g_c[i]->ver_gaps; }
    double cpu = (double)(p1.ticks - p0.ticks) / (double)sysconf(_SC_CLK_TCK) / ((double)elapsed / 1000.0) * 100.0;
    int ncm = ncmd < MAXC * 400 ? ncmd : MAXC * 400, nb = nbc < MAXC * 400 ? nbc : MAXC * 400;
    printf("  %3d client | %d trận | %.1f s | lệnh gửi %d (%.0f/s), có kết quả %d, bị từ chối %d, lỗi %d, mất %d, kết nối đóng %d, lệch phiên bản %d\n",
           g_n, matches, elapsed / 1000.0, sent, sent * 1000.0 / (double)elapsed, ncmd, rejected, errors, lost, closed, gaps);
    printf("      độ trễ lệnh      p50 %lld  p95 %lld  p99 %lld ms\n", (long long)pct(cmd, ncm, 50), (long long)pct(cmd, ncm, 95), (long long)pct(cmd, ncm, 99));
    printf("      độ trễ phát tán  p50 %lld  p95 %lld  p99 %lld ms (%d mẫu)\n", (long long)pct(bc, nb, 50), (long long)pct(bc, nb, 95), (long long)pct(bc, nb, 99), nb);
    printf("      server: %d tiến trình, CPU %.1f%% (tổng, 1 lõi = 100%%), RSS %ld MiB, I/O %.2f MiB/s, fd supervisor %d->%d lobby %d\n",
           nproc1, cpu, p1.rss_kb / 1024, (double)(p1.io - p0.io) / 1048576.0 / ((double)elapsed / 1000.0), fd_sup0, fd_sup1, fd_lob1);
    (void)nproc0;
    /* churn: nửa số client đóng đột ngột, phần còn lại ở lại; rồi tắt server và kiểm zombie / fd */
    for (int i = 0; i < g_n; i += 2) cl_close(g_c[i], true);
    int64_t cd = cq_now_ms() + 1500;
    while (cq_now_ms() < cd) pump_all(20);
    int z = -1; pid_t kids[64];
    int nk = children_of(s.pid, kids, 64, &z);
    printf("      sau churn (một nửa rời đột ngột): tiến trình con %d, zombie %d, fd supervisor %d\n", nk, z, fd_count(s.pid));
    int bad = (errors || lost || z > 0 || (closed > 0));
    for (int i = 0; i < g_n; i++) cfree(g_c[i]);
    int rc = srv_stop(&s, SIGTERM, 8000);
    printf("      tắt server: mã thoát %d\n", rc);
    return bad || rc != 0;
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    char err[160];
    if (qbank_load(&g_bank, GE_QBANK_PATH, err, sizeof(err)) != 0) { fprintf(stderr, "question bank: %s\n", err); return 2; }
    int levels[8], n = 0;
    for (int i = 1; i < argc && n < 8; i++) levels[n++] = atoi(argv[i]);
    if (!n) { levels[0] = 9; levels[1] = 45; levels[2] = 99; n = 3; }
    int bad = 0;
    printf("Stress GAMEPLAY (tick 1000 ms, mỗi client ~10 lệnh di chuyển/giây)\n");
    for (int i = 0; i < n; i++) bad |= run_level(levels[i] > MAXC - 10 ? MAXC - 10 : levels[i]);
    printf(bad ? "KẾT QUẢ: CÓ VẤN ĐỀ\n" : "KẾT QUẢ: không có lỗi / mất lệnh / kết nối rớt / zombie\n");
    return bad;
}
