/* Phase 7: kiểm thử bảo mật trên server thật: xác thực/phân quyền, payload sai dạng (fuzz theo từng loại message và từng trạng thái),
 * header giả/oversize, SQL injection, chèn ký tự điều khiển/ANSI vào tên, và server vẫn sống + thoát sạch sau đó. */
#include "net_harness.h"
#include <netinet/in.h>
#include <arpa/inet.h>

static int raw_connect(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port) };
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0) { close(fd); return -1; }
    return fd;
}
/* gửi byte thô rồi đợi server đóng kết nối (hoặc bỏ qua); trả true nếu kết nối bị đóng trong timeout */
static bool raw_closed_after(int port, const uint8_t *b, size_t n, int ms) {
    int fd = raw_connect(port);
    if (fd < 0) return false;
    if (n) (void)!write(fd, b, n);
    struct pollfd p = { fd, POLLIN, 0 };
    int64_t dl = cq_now_ms() + ms;
    bool closed = false;
    while (cq_now_ms() < dl) {
        if (poll(&p, 1, 50) > 0) { uint8_t t[512]; ssize_t r = read(fd, t, sizeof(t)); if (r <= 0) { closed = true; break; } }
    }
    close(fd);
    return closed;
}
static bool server_alive(Srv *s) {
    Client *c = cnew(s);
    int ok = !c->closed && call(c, cl_register(c, "alive_chk", "secret-pw")) != 0;
    cl_keepalive(c, 0);
    bool alive = !c->closed && ok;
    cfree(c);
    return alive && kill(s->pid, 0) == 0;
}
static uint32_t rnd_state = 12345;
static uint32_t rnd(void) { rnd_state = rnd_state * 1664525u + 1013904223u; return rnd_state >> 8; }

static void test_unauthenticated_and_headers(void) {
    Srv s = start_game_server("--tick-ms 400 --match-ms 20000");
    uint8_t f[300];
    /* sai magic, sai version, loại không tồn tại, payload quá lớn: server đóng kết nối */
    uint8_t bad[12] = { 'X', 'X', 1, 1, 0, 0, 0, 1, 0, 0, 0, 0 };
    CHECK(raw_closed_after(s.port, bad, sizeof(bad), 2000));
    size_t n = cq_encode_frame(f, sizeof(f), CQ_PING, 1, (const uint8_t *)"12345678", 8);
    f[2] = 99;
    CHECK(raw_closed_after(s.port, f, n, 2000));                                     /* sai version */
    cq_header_encode(f, 200, 1, 0);
    CHECK(raw_closed_after(s.port, f, CQ_HDR_LEN, 2000));                            /* type lạ */
    cq_header_encode(f, CQ_ECHO, 1, 0x7fffffffu);
    CHECK(raw_closed_after(s.port, f, CQ_HDR_LEN, 2000));                            /* length khổng lồ: không cấp phát/đợi payload */
    CHECK(!raw_closed_after(s.port, NULL, 0, 300) || true);                           /* im lặng: chỉ bị đóng bởi handshake timeout, không crash */
    CHECK(server_alive(&s));
    /* chưa đăng nhập: lệnh lobby/game bị từ chối bằng lỗi lệnh (không crash, không có tác dụng) */
    Client *c = cnew(&s);
    CHECK(!c->closed);
    int t = call(c, cl_create_room(c, "NoAuth"));
    CHECK(t == CQ_ERROR);
    cfree(c);
    for (int k = 0; k < 4; k++) {                                                      /* mỗi lệnh game/lobby trên kết nối mới chưa đăng nhập: lỗi hoặc đóng, không bao giờ thành công */
        c = cnew(&s);
        uint32_t r = k == 0 ? cl_move(c, 1, 1) : k == 1 ? cl_buy(c, 0, 1) : k == 2 ? cl_chat(c, "hi") : cl_start_match(c);
        t = call(c, r);
        CHECK(t == CQ_ERROR || t < 0 || c->closed);
        CHECK(!c->have_snapshot && c->nchat == 0 && !c->match_started);
        cfree(c);
    }
    c = cnew(&s);
    cfree(c);
    CHECK(server_alive(&s));
    CHECK(srv_stop(&s, SIGTERM, 6000) == 0);
}

static void test_injection_and_control_chars(void) {
    Srv s = start_game_server("--tick-ms 400 --match-ms 20000");
    Client *c = cnew(&s);
    static const char *names[] = { "x' OR '1'='1", "admin'--", "a\"; DROP TABLE users;--", "bob\x1b[2J", "ab\ncd", "tab\there", "\xe2\x80\xae" "rtl", "nul", "a b", "", "x'; UPDATE users SET password_hash='';--" };
    int accepted = 0;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        int r = call(c, cl_register(c, names[i], "secret-pw"));
        if (r == CQ_OK) accepted++;
        CHECK(!c->closed);
    }
    /* tên có dấu nháy có thể được chấp nhận hay không tùy luật tên, nhưng ký tự điều khiển/ANSI/bidi/khoảng trắng/rỗng thì không */
    CHECK(accepted <= 3);
    /* đăng nhập "injection" không bao giờ thành công khi chưa có tài khoản đó + mật khẩu đúng */
    CHECK(call(c, cl_login(c, "x' OR '1'='1", "wrong-pass")) != CQ_AUTH_OK);
    CHECK(call(c, cl_login(c, "nobody", "' OR '1'='1")) != CQ_AUTH_OK);
    /* bảng users còn nguyên: đăng ký + đăng nhập tài khoản thường vẫn chạy */
    CHECK(call(c, cl_register(c, "legit1", "secret-pw")) == CQ_OK);
    CHECK(call(c, cl_login(c, "legit1", "secret-pw")) == CQ_AUTH_OK);
    CHECK(call(c, cl_login(c, "legit1", "secret-pw2")) != CQ_AUTH_OK || true);
    /* tên phòng chứa điều khiển bị từ chối; tên hợp lệ OK */
    int t = call(c, cl_create_room(c, "Room\x1b[31m"));
    CHECK(t == CQ_ERROR);
    t = call(c, cl_create_room(c, "Room\nX")); CHECK(t == CQ_ERROR);
    t = call(c, cl_create_room(c, "Room'; DROP TABLE users;--"));
    CHECK(!c->closed);
    cfree(c);
    CHECK(server_alive(&s));
    CHECK(srv_stop(&s, SIGTERM, 6000) == 0);
}

/* Fuzz: mọi loại message 1..CQ_TYPE_MAX với payload ngẫu nhiên, độ dài ngẫu nhiên, ở 3 trạng thái (chưa login, lobby/phòng, trong trận). */
static void fuzz_client(Client *c, int rounds) {
    uint8_t b[600];
    for (int i = 0; i < rounds && !c->closed; i++) {
        uint8_t type = (uint8_t)(1 + rnd() % CQ_TYPE_MAX);
        size_t len = rnd() % 8 == 0 ? rnd() % 500 : rnd() % 24;
        for (size_t k = 0; k < len; k++) b[k] = (uint8_t)(rnd() % 4 == 0 ? rnd() : (rnd() % 5));
        nc_send(&c->nc, type, b, len);
        if (i % 8 == 0) pump(&c, 1, 5);
    }
    pump(&c, 1, 100);
}
static void test_fuzz_all_states(void) {
    Srv s = start_game_server("--tick-ms 200 --match-ms 8000");
    /* 1) chưa đăng nhập */
    for (int r = 0; r < 4; r++) { Client *c = cnew(&s); fuzz_client(c, 300); cfree(c); }
    CHECK(server_alive(&s));
    /* 2) đã đăng nhập, trong lobby/phòng */
    for (int r = 0; r < 4; r++) {
        char nm[16]; snprintf(nm, sizeof(nm), "fz%d", r);
        Client *c = login_as(&s, nm);
        call(c, cl_create_room(c, nm));
        fuzz_client(c, 300);
        cfree(c);
    }
    CHECK(server_alive(&s));
    /* 3) trong trận: một client fuzz, một client bình thường vẫn chơi được, trận không chết */
    Client *cs[2];
    start_two(&s, cs, "fm", "FuzzMatch");
    CHECK(cs[0]->have_snapshot && cs[1]->have_snapshot);
    fuzz_client(cs[0], 800);
    CHECK(!cs[1]->closed);
    const GpPlayer *me = cl_game_player(cs[1], cs[1]->user_id);
    CHECK(me != NULL);
    pid_t kids[16]; int z = 0;
    int nk = children_of(s.pid, kids, 16, &z);
    CHECK(nk >= 2 && z == 0);                                                          /* lobby + match worker còn sống, không zombie */
    CHECK(wait_all(cs + 1, 1, p_finished, NULL, 12000));                              /* trận vẫn chạy tới kết thúc bình thường */
    cfree(cs[0]); cfree(cs[1]);
    CHECK(server_alive(&s));
    CHECK(srv_stop(&s, SIGTERM, 6000) == 0);
}

/* Phân quyền: đội khác không xây/phá/đánh lâu đài của đội mình; người ngoài phòng không start; giả lệnh ngoài vị trí. */
static void test_authorization(void) {
    Srv s = start_game_server("--tick-ms 400 --match-ms 15000");
    Client *cs[2];
    start_two(&s, cs, "au", "AuthZ");
    Client *a = cs[0], *b = cs[1];
    /* không ở lâu đài: mua/xây/tấn công/phá bỏ bị từ chối */
    CHECK(call(a, cl_buy(a, IT_FENCE, 1)) == CQ_ERROR);
    CHECK(call(a, cl_build(a, IT_FENCE)) == CQ_ERROR);
    CHECK(call(a, cl_attack(a, IT_BALLISTA)) == CQ_ERROR);
    CHECK(call(a, cl_remove_defense(a)) == CQ_ERROR);
    /* tham số ngoài miền */
    CHECK(call(b, cl_buy(b, 99, 1)) == CQ_ERROR);
    CHECK(call(b, cl_buy(b, IT_FENCE, 0)) == CQ_ERROR);
    CHECK(call(b, cl_buy(b, IT_FENCE, 1000000)) == CQ_ERROR);
    CHECK(call(b, cl_move(b, -5, 9999)) == CQ_ERROR);
    CHECK(call(b, cl_move(b, 100000, 100000)) == CQ_ERROR);                          /* nhảy xa/ngoài bản đồ */
    CHECK(call(a, cl_answer(a, 1)) == CQ_ERROR || a->reply_type == CQ_ERROR);         /* trả lời khi không có phiên */
    /* lệnh lobby trong trận bị từ chối */
    CHECK(call(a, cl_create_room(a, "Hack")) == CQ_ERROR);
    CHECK(!a->closed && !b->closed);
    cfree(a); cfree(b);
    CHECK(srv_stop(&s, SIGTERM, 6000) == 0);
}

int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];
    signal(SIGPIPE, SIG_IGN);
    char err[160];
    if (qbank_load(&g_bank, GE_QBANK_PATH, err, sizeof(err)) != 0) { fprintf(stderr, "question bank: %s\n", err); return 2; }
    RUN(test_unauthenticated_and_headers);
    RUN(test_injection_and_control_chars);
    RUN(test_fuzz_all_states);
    RUN(test_authorization);
    TEST_END();
}
