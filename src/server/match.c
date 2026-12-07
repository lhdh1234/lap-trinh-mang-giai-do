/* Match role: một Match Worker nhận cả phòng từ Lobby (hand-off), báo danh tính từng người (MATCH_STARTED), gửi
 * MATCH_BOOTSTRAP và GAME_SNAPSHOT, rồi CHẠY Game Engine của trận (Phase 4: game.c) trong chính vòng poll của worker.
 *
 * Adoption protocol (messages arrive from the supervisor on the control socket, in order):
 *   IPC_HANDOFF  x N   one client socket + user/team + the bytes the lobby had already read from it
 *   IPC_HANDOFF_DONE   count = how many were sent -> game starts, buffered requests are processed,
 *                      and IPC_HANDOFF_ACK tells the lobby it may close its copies of the descriptors.
 *
 * Timer: không có thread/sleep. `next_deadline` đưa tick kế tiếp / hạn trận / lần sync giờ vào poll timeout; mọi lệnh
 * của client và mọi lần thức dậy đều gọi game_advance trước, nên tick đến muộn vẫn được trả đúng (không mất, không trùng). */
#include "conquest/game.h"
#include "conquest/game_proto.h"
#include "conquest/lobby_proto.h"
#include "worker_core.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    uint32_t user_id; uint8_t team; char name[LB_USER_MAX + 1];
    uint32_t last_req;                 /* id của lệnh gần nhất đã nhận: phải tăng nghiêm ngặt */
    int64_t chat_t[GE_CHAT_BURST];     /* thời điểm các tin chat gần nhất (cửa sổ trượt chống spam) */
    int chat_i;
    int64_t last_resync_ms;
} Member;
typedef struct {
    int adopted;
    bool started, had_clients;
    int64_t born_ms;
    Game game;
    bool game_ok, finish_sent;
    uint32_t pub;                  /* phiên bản CÔNG KHAI của trận: tăng đúng 1 cho mỗi sự kiện broadcast (xem PROTOCOL.md) */
    int64_t next_sync_ms;
} Match;
#define M(w) ((Match *)(w)->app)

static QBank g_bank;           /* nạp một lần ở tiến trình cha, thừa kế qua fork */
static bool g_bank_ok;

int match_bank_load(const char *path, char *err, size_t errcap) {
    if (qbank_load(&g_bank, path, err, errcap) != 0) return -1;
    if (qbank_check_counts(&g_bank, err, errcap) != 0) return -1;
    g_bank_ok = true;
    return 0;
}

static int match_init(Worker *w) {
    Match *m = calloc(1, sizeof(*m));
    if (!m) return 1;
    m->born_ms = cq_now_ms();
    w->app = m;
    if (!g_bank_ok) { logger_log(w->lg, LOG_ERROR, "question bank is not loaded"); return 1; }
    IpcMatchInfo mi = { w->spec.room_id, w->spec.id, (uint32_t)getpid(), 0 };
    if (worker_ctl_send(w, IPC_WORKER_READY, 0, &mi, sizeof(mi)) != 0) return 1;
    return 0;
}

static void match_fini(Worker *w) { free(w->app); w->app = NULL; }

static void adopt(Worker *w, IpcMsg *msg, int fd) {
    IpcHandoff hd;
    if (fd < 0 || msg->len < sizeof(hd)) { if (fd >= 0) close(fd); return; }
    memcpy(&hd, msg->data, sizeof(hd));
    hd.name[LB_USER_MAX] = 0;
    Conn *c = worker_add_conn(w, fd, msg->session, true);        /* closes fd and reports CLIENT_LEFT when it refuses */
    if (!c) return;
    Member *mem = calloc(1, sizeof(*mem));
    if (!mem) { conn_kill(c, "out of memory"); return; }
    mem->user_id = hd.user_id; mem->team = hd.team;
    snprintf(mem->name, sizeof(mem->name), "%s", hd.name);
    c->app = mem;
    snprintf(c->name, sizeof(c->name), "%s", hd.name);
    c->frozen = true;                                            /* silent until the bootstrap has been queued */
    size_t left = hd.leftover_len;
    if (left && sizeof(hd) + left <= msg->len) {
        size_t put = inbuf_append(&c->in, msg->data + sizeof(hd), left);
        if (put != left) conn_kill(c, "hand-off buffer overflow");
    }
    M(w)->adopted++;
    M(w)->had_clients = true;
    logger_log(w->lg, LOG_INFO, "adopted session %u: user '%s' (id %u), team %u, %zu byte(s) carried over", c->session, hd.name, hd.user_id, hd.team, left);
}

/* ---------- gửi dữ liệu game ---------- */
static void send_one(Conn *c, uint8_t type, uint32_t req, const uint8_t *p, size_t n) {
    if (!c || c->dead) return;
    if (!n || !conn_send(c, type, req, p, n)) conn_kill(c, "send queue overflow");
}
static void broadcast(Worker *w, uint8_t type, const uint8_t *p, size_t n) {
    for (int i = 0; i < w->nconns; i++) if (w->conns[i]->app && !w->conns[i]->dead) send_one(w->conns[i], type, 0, p, n);
}

static uint32_t clamp_ms(int64_t v) { return v < 0 ? 0 : v > 0xFFFFFFFFLL ? 0xFFFFFFFFu : (uint32_t)v; }

static uint32_t next_tick_in(const Game *g, int64_t now) {
    return g->state == GS_RUNNING ? clamp_ms(g->next_tick_ms - now) : 0;
}

static size_t pack_snapshot(const Game *g, uint32_t pub, int64_t now, uint8_t *out, size_t cap) {
    GpSnapshot s;
    memset(&s, 0, sizeof(s));
    s.version = pub; s.state = (uint8_t)g->state;
    s.remaining_ms = clamp_ms(game_remaining_ms(g, now)); s.next_tick_ms = next_tick_in(g, now); s.ticks = g->ticks_done;
    for (int t = 0; t < LB_TEAMS; t++) {
        for (int r = 0; r < RES_COUNT; r++) s.res[t][r] = g->res[t][r];
        for (int m = 0; m < GM_MINES; m++) for (int r = 0; r < GE_MINE_RES; r++) if (g->right[t][m][r].held) s.rights[t] |= 1u << (m * GE_MINE_RES + r);
    }
    for (int i = 0; i < g->npl && s.n < LB_ROOM_CAP; i++) {
        const GamePlayer *p = &g->pl[i];
        GpPlayer *o = &s.p[s.n++];
        o->user_id = p->user_id; o->team = p->team; o->x = p->x; o->y = p->y; o->connected = p->connected;
        snprintf(o->name, sizeof(o->name), "%s", p->name);
    }
    for (int c = 0; c < GM_CASTLES; c++) {
        s.castle[c].owner = (uint8_t)(g->castle[c].owner + 1);
        s.castle[c].item = g->castle[c].item < 0 ? GP_NO_ITEM : (uint8_t)g->castle[c].item;
        s.castle[c].def = g->castle[c].def; s.castle[c].cversion = g->castle[c].version;
    }
    return gp_pack_snapshot(out, cap, &s);
}

static void send_resources(Worker *w, const Game *g) {
    GpResources r;
    memset(&r, 0, sizeof(r));
    r.version = ++M(w)->pub; r.tick_no = g->ticks_done;
    for (int t = 0; t < LB_TEAMS; t++) for (int k = 0; k < RES_COUNT; k++) r.res[t][k] = g->res[t][k];
    uint8_t b[128];
    size_t n = gp_pack_resources(b, sizeof(b), &r);
    broadcast(w, CQ_RESOURCE_UPDATED, b, n);
}

static void send_time_sync(Worker *w, int64_t now) {
    Match *m = M(w);
    GpTimeSync t = { m->pub, clamp_ms(game_remaining_ms(&m->game, now)), next_tick_in(&m->game, now), (uint8_t)m->game.state };
    uint8_t b[32];
    size_t n = gp_pack_time_sync(b, sizeof(b), &t);
    broadcast(w, CQ_MATCH_TIME_SYNC, b, n);
    m->next_sync_ms = now + GE_TIME_SYNC_MS;
}

static void send_castle(Worker *w, int c, int reason) {
    const GameCastle *cs = &M(w)->game.castle[c];
    GpCastleUpdate u = { ++M(w)->pub, (uint8_t)c, (uint8_t)(cs->owner + 1), cs->item < 0 ? GP_NO_ITEM : (uint8_t)cs->item, cs->def, cs->version, (uint8_t)reason };
    uint8_t b[32];
    broadcast(w, CQ_CASTLE_STATE_UPDATED, b, gp_pack_castle_update(b, sizeof(b), &u));
}

/* Kho thuộc về đội: chỉ gửi cho thành viên đội đó (đội khác không xem được kho của nhau). */
static void send_inventory(Worker *w, Conn *only, int team) {
    GpInventory inv;
    memset(&inv, 0, sizeof(inv));
    inv.n = IT_COUNT;
    for (int i = 0; i < IT_COUNT; i++) inv.count[i] = M(w)->game.inv[team][i];
    uint8_t b[64];
    size_t n = gp_pack_inventory(b, sizeof(b), &inv);
    for (int i = 0; i < w->nconns; i++) {
        Conn *c = w->conns[i];
        const Member *mem = c->app;
        if (!mem || c->dead || (only && c != only) || mem->team != team + 1) continue;
        send_one(c, CQ_INVENTORY_STATE, 0, b, n);
    }
}

static void send_catalog(Conn *c) {
    GpCatalog cat;
    memset(&cat, 0, sizeof(cat));
    cat.n = IT_COUNT;
    for (int i = 0; i < IT_COUNT; i++) {
        const ItemDef *d = &item_catalog[i];
        cat.it[i].id = d->id; cat.it[i].kind = d->kind; cat.it[i].power = d->power;
        for (int k = 0; k < 3; k++) cat.it[i].cost[k] = d->cost[k];
        snprintf(cat.it[i].name, sizeof(cat.it[i].name), "%s", d->name);
    }
    uint8_t b[256];
    send_one(c, CQ_ITEM_CATALOG, 0, b, gp_pack_catalog(b, sizeof(b), &cat));
}

static void send_finished(Worker *w) {
    Match *m = M(w);
    if (m->finish_sent) return;                                   /* MATCH_FINISHED đúng một lần */
    m->finish_sent = true;
    const Game *g = &m->game;
    GpFinished f;
    memset(&f, 0, sizeof(f));
    f.version = ++m->pub; f.ticks = g->ticks_done; f.n = LB_TEAMS;
    int order[LB_TEAMS];
    game_rank(g, order);
    for (int i = 0; i < LB_TEAMS; i++) {
        f.r[i].team = (uint8_t)order[i];
        f.r[i].castles = (uint8_t)game_castles_owned(g, order[i]);
        for (int k = 0; k < RES_COUNT; k++) f.r[i].res[k] = g->res[order[i]][k];
    }
    uint8_t b[128];
    size_t n = gp_pack_finished(b, sizeof(b), &f);
    broadcast(w, CQ_MATCH_FINISHED, b, n);
    logger_log(w->lg, LOG_INFO, "match %u finished after %u tick(s); winner: team %d", w->spec.id, g->ticks_done, order[0] + 1);
}

/* Xử lý tick/hạn trận đến hạn và phát kết quả. Gọi trước mỗi lệnh và mỗi lần thức dậy. */
static void advance(Worker *w) {
    Match *m = M(w);
    if (!m->game_ok) return;
    int64_t now = cq_now_ms();
    GameAdv adv;
    game_advance(&m->game, now, &adv);
    if (adv.ticks) {
        send_resources(w, &m->game);
        logger_log(w->lg, LOG_DEBUG, "match %u: %u tick(s) paid (tick #%u)", w->spec.id, adv.ticks, m->game.ticks_done);
    }
    if (adv.finished_now) { send_time_sync(w, now); send_finished(w); }
}

static void start_match(Worker *w, uint32_t expected) {
    Match *m = M(w);
    if (expected == 0 || m->adopted == 0) { worker_begin_shutdown(w, "nobody to play"); return; }
    GameMember members[LB_ROOM_CAP];
    int nm = 0;
    LbBootstrap boot;
    memset(&boot, 0, sizeof(boot));
    boot.match_id = w->spec.id;
    for (int i = 0; i < w->nconns && nm < LB_ROOM_CAP; i++) {
        Conn *c = w->conns[i];
        Member *mem = c->app;
        if (!mem || c->dead) continue;
        members[nm] = (GameMember){ mem->user_id, mem->team, "" };
        snprintf(members[nm].name, sizeof(members[nm].name), "%s", mem->name);
        LbPlayer *p = &boot.p[boot.n++];
        p->user_id = mem->user_id; p->team = mem->team; p->x = LB_MOCK_SPAWN_X; p->y = LB_MOCK_SPAWN_Y;
        snprintf(p->name, sizeof(p->name), "%s", mem->name);
        nm++;
    }
    GameParams gp;
    game_params_default(&gp);
    if (w->cfg->tick_ms > 0) gp.tick_ms = w->cfg->tick_ms;                       /* chỉ để test/demo; -1 = mặc định */
    if (w->cfg->match_ms > 0) gp.match_ms = w->cfg->match_ms;
    if (w->cfg->move_cooldown_ms >= 0) gp.move_cooldown_ms = w->cfg->move_cooldown_ms;
    int64_t now = cq_now_ms();
    uint32_t seed = (uint32_t)now ^ ((uint32_t)getpid() * 2654435761u) ^ (w->spec.id * 40503u);
    if (game_init(&m->game, &g_bank, &gp, w->spec.id, seed, now, members, nm) != 0) {
        logger_log(w->lg, LOG_ERROR, "match %u: game_init failed", w->spec.id);
        worker_begin_shutdown(w, "game init failed");
        return;
    }
    m->game_ok = true;
    m->next_sync_ms = now + GE_TIME_SYNC_MS;
    uint8_t bb[1024], sb[1024];
    size_t blen = lb_pack_bootstrap(bb, sizeof(bb), &boot);
    size_t slen = pack_snapshot(&m->game, m->pub, now, sb, sizeof(sb));
    for (int i = 0; i < w->nconns; i++) {
        Conn *c = w->conns[i];
        Member *mem = c->app;
        if (!mem || c->dead) continue;
        LbMatchStarted ms = { w->spec.id, w->spec.room_id, (uint32_t)getpid(), mem->user_id, mem->team, "" };
        snprintf(ms.username, sizeof(ms.username), "%s", mem->name);
        uint8_t mb[96];
        size_t mlen = lb_pack_match_started(mb, sizeof(mb), &ms);
        if (!conn_send(c, CQ_MATCH_STARTED, 0, mb, mlen) || !blen || !conn_send(c, CQ_MATCH_BOOTSTRAP, 0, bb, blen) ||
            !slen || !conn_send(c, CQ_GAME_SNAPSHOT, 0, sb, slen)) conn_kill(c, "send queue overflow");
        else { send_catalog(c); send_inventory(w, c, mem->team - 1); }
    }
    m->started = true;
    IpcMatchInfo mi = { w->spec.room_id, w->spec.id, (uint32_t)getpid(), 0 };
    worker_ctl_send(w, IPC_HANDOFF_ACK, 0, &mi, sizeof(mi));
    logger_log(w->lg, LOG_INFO, "match %u started with %d player(s): tick %lld ms, duration %lld ms", w->spec.id, m->adopted,
               (long long)gp.tick_ms, (long long)gp.match_ms);
    for (int i = 0; i < w->nconns; i++) if (!w->conns[i]->dead) conn_unfreeze(w, w->conns[i]);
}

static void match_on_ctl(Worker *w, IpcMsg *msg, int fd) {
    if (msg->type == IPC_HANDOFF) { adopt(w, msg, fd); return; }
    if (fd >= 0) close(fd);
    if (msg->type == IPC_HANDOFF_DONE && msg->len >= sizeof(IpcMatchInfo)) {
        IpcMatchInfo mi;
        memcpy(&mi, msg->data, sizeof(mi));
        start_match(w, mi.code);
    }
}

/* ---------- lệnh game của client ---------- */
static CqErrorCode map_err(GameErr e) {
    switch (e) {
    case GE_E_FINISHED: return CQ_E_GAME_OVER;
    case GE_E_BAD_MOVE: case GE_E_COOLDOWN: return CQ_E_BAD_MOVE;
    case GE_E_NO_MINE: return CQ_E_NO_MINE;
    case GE_E_NO_QUIZ: return CQ_E_NO_QUIZ;
    case GE_E_HAVE_RIGHT: return CQ_E_HAVE_RIGHT;
    case GE_E_RIGHT_LIMIT: return CQ_E_RIGHT_LIMIT;
    case GE_E_NOT_PLAYER: return CQ_E_BAD_STATE;
    case GE_E_NO_CASTLE: return CQ_E_NO_CASTLE;
    case GE_E_OWN_CASTLE: return CQ_E_OWN_CASTLE;
    case GE_E_DEFENDED: return CQ_E_DEFENDED;
    case GE_E_NO_DEFENSE: return CQ_E_NO_DEFENSE;
    case GE_E_NO_ITEM: return CQ_E_NO_ITEM;
    case GE_E_FUNDS: return CQ_E_FUNDS;
    case GE_E_HAS_DEFENSE: return CQ_E_HAS_DEFENSE;
    case GE_E_NOT_OWNER: return CQ_E_NOT_OWNER;
    case GE_E_INV_FULL: return CQ_E_INV_FULL;
    case GE_E_STALE: return CQ_E_NO_QUIZ;
    default: return CQ_E_INVALID_INPUT;
    }
}

static void do_move(Worker *w, Conn *c, uint32_t req, const uint8_t *pl, size_t n) {
    Match *m = M(w);
    Member *mem = c->app;                                         /* danh tính lấy từ kết nối, KHÔNG từ payload */
    int x, y;
    if (!gp_unpack_move_request(pl, n, &x, &y)) { conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "bad move request"); return; }
    GameErr e = game_move(&m->game, mem->user_id, x, y, cq_now_ms());
    if (e != GE_OK) { conn_reply_error(w, c, req, map_err(e), game_err_text(e)); return; }
    GpMoveResult r = { m->pub, (uint8_t)x, (uint8_t)y };
    uint8_t b[32];
    send_one(c, CQ_MOVE_RESULT, req, b, gp_pack_move_result(b, sizeof(b), &r));
    GpPlayerMoved pm = { ++m->pub, mem->user_id, (uint8_t)x, (uint8_t)y, 1 };
    broadcast(w, CQ_PLAYER_MOVED, b, gp_pack_player_moved(b, sizeof(b), &pm));
}

static void do_interact(Worker *w, Conn *c, uint32_t req, const uint8_t *pl, size_t n) {
    Match *m = M(w);
    Member *mem = c->app;
    if (n != 1) { conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "bad interact request"); return; }
    GameQuiz q;
    GameErr e = game_interact(&m->game, mem->user_id, pl[0], cq_now_ms(), &q);
    if (e != GE_OK) { conn_reply_error(w, c, req, map_err(e), game_err_text(e)); return; }
    GpQuiz gq;
    memset(&gq, 0, sizeof(gq));
    gq.session = q.session; gq.mine = q.mine; gq.res = q.res; gq.question_id = q.question->id;    /* KHÔNG gửi correct/explanation */
    snprintf(gq.text, sizeof(gq.text), "%s", q.question->text);
    for (int i = 0; i < 4; i++) snprintf(gq.opt[i], sizeof(gq.opt[i]), "%s", q.question->opt[i]);
    uint8_t b[1400];
    send_one(c, CQ_QUIZ_DATA, req, b, gp_pack_quiz(b, sizeof(b), &gq));
}

static void do_answer(Worker *w, Conn *c, uint32_t req, const uint8_t *pl, size_t n) {
    Match *m = M(w);
    Member *mem = c->app;
    uint32_t session;
    int choice;
    if (!gp_unpack_answer(pl, n, &session, &choice)) { conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "bad answer"); return; }
    GameAnswer a;
    GameErr e = game_answer(&m->game, mem->user_id, session, choice, cq_now_ms(), &a);
    if (e != GE_OK) { conn_reply_error(w, c, req, map_err(e), game_err_text(e)); return; }
    GpQuizResult r = { session, a.correct, (uint8_t)(a.captured ? 3 : a.granted ? 1 : a.correct ? 2 : 0), a.mine, a.res };
    uint8_t b[32];
    send_one(c, CQ_QUIZ_RESULT, req, b, gp_pack_quiz_result(b, sizeof(b), &r));
    if (a.captured) {
        int c = a.mine - GM_MINES;
        send_castle(w, c, GP_CASTLE_CAPTURED);
        logger_log(w->lg, LOG_INFO, "match %u: team %u captured castle C%d (answered by '%s')", w->spec.id, mem->team, c + 1, mem->name);
    }
    if (a.granted) {
        GpRight rt = { ++m->pub, (uint8_t)(mem->team - 1), a.mine, a.res, 1 };
        broadcast(w, CQ_MINING_RIGHT_UPDATED, b, gp_pack_right(b, sizeof(b), &rt));
        logger_log(w->lg, LOG_INFO, "match %u: team %u now mines %s of mine M%d (answered by '%s')", w->spec.id, mem->team,
                   a.res == RES_WOOD ? "wood" : a.res == RES_STONE ? "stone" : "iron", a.mine + 1, mem->name);
    }
}

static void do_buy(Worker *w, Conn *c, uint32_t req, const uint8_t *pl, size_t n) {
    Match *m = M(w);
    Member *mem = c->app;
    int item, qty;
    if (!gp_unpack_buy_request(pl, n, &item, &qty)) { conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "bad buy request"); return; }
    GameBuy r;
    GameErr e = game_buy(&m->game, mem->user_id, item, (uint32_t)qty, cq_now_ms(), &r);
    if (e != GE_OK) { conn_reply_error(w, c, req, map_err(e), game_err_text(e)); return; }
    GpBuyResult x = { r.item, (uint16_t)r.qty, r.new_count };
    uint8_t b[16];
    send_one(c, CQ_SHOP_BUY_RESULT, req, b, gp_pack_buy_result(b, sizeof(b), &x));
    send_inventory(w, NULL, mem->team - 1);
    send_resources(w, &m->game);                                  /* tài nguyên của đội đã đổi: cho mọi người xem */
    logger_log(w->lg, LOG_INFO, "match %u: team %u bought %ux %s ('%s')", w->spec.id, mem->team, r.qty, item_catalog[r.item].name, mem->name);
}

static void do_build(Worker *w, Conn *c, uint32_t req, const uint8_t *pl, size_t n, bool remove) {
    Match *m = M(w);
    Member *mem = c->app;
    GameBuild r;
    GameErr e;
    if (remove) e = game_remove_defense(&m->game, mem->user_id, cq_now_ms(), &r);
    else {
        if (n != 1) { conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "bad build request"); return; }
        e = game_build(&m->game, mem->user_id, pl[0], cq_now_ms(), &r);
    }
    if (e != GE_OK) { conn_reply_error(w, c, req, map_err(e), game_err_text(e)); return; }
    GpBuildResult x = { r.castle, remove ? GP_NO_ITEM : r.item, r.def };
    uint8_t b[16];
    send_one(c, CQ_DEFENSE_BUILD_RESULT, req, b, gp_pack_build_result(b, sizeof(b), &x));
    send_castle(w, r.castle, remove ? GP_CASTLE_REMOVED : GP_CASTLE_BUILT);
    if (!remove) send_inventory(w, NULL, mem->team - 1);
    logger_log(w->lg, LOG_INFO, "match %u: team %u %s on C%d ('%s')", w->spec.id, mem->team, remove ? "removed its defence" : "built a defence", r.castle + 1, mem->name);
}

static void do_attack(Worker *w, Conn *c, uint32_t req, const uint8_t *pl, size_t n) {
    Match *m = M(w);
    Member *mem = c->app;
    if (n != 1) { conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "bad attack request"); return; }
    GameAttack r;
    GameErr e = game_attack(&m->game, mem->user_id, pl[0], cq_now_ms(), &r);
    if (e != GE_OK) { conn_reply_error(w, c, req, map_err(e), game_err_text(e)); return; }
    GpAttackResult x = { r.castle, r.weapon, r.destroyed, r.atk, r.def_before };
    uint8_t b[16];
    send_one(c, CQ_ATTACK_RESULT, req, b, gp_pack_attack_result(b, sizeof(b), &x));
    send_inventory(w, NULL, mem->team - 1);
    if (r.destroyed) send_castle(w, r.castle, GP_CASTLE_DESTROYED);
    logger_log(w->lg, LOG_INFO, "match %u: team %u attacked C%d with %s (ATK %u vs DEF %u): %s", w->spec.id, mem->team, r.castle + 1,
               item_catalog[r.weapon].name, r.atk, r.def_before, r.destroyed ? "defence destroyed" : "held");
}

/* Chat đội: danh tính và đội lấy từ kết nối; nội dung được kiểm tra; chỉ gửi cho cùng đội trong cùng trận. */
static void do_chat(Worker *w, Conn *c, uint32_t req, const uint8_t *pl, size_t n) {
    Match *m = M(w);
    Member *mem = c->app;
    char text[GE_CHAT_MAX_BYTES + 1];
    if (m->game.state != GS_RUNNING) { conn_reply_error(w, c, req, CQ_E_GAME_OVER, "chat is closed: the match is over"); return; }
    if (!gp_unpack_chat_send(pl, n, text, sizeof(text))) { conn_reply_error(w, c, req, CQ_E_INVALID_INPUT, "invalid chat message"); return; }
    int64_t now = cq_now_ms();
    if (mem->chat_t[mem->chat_i] && now - mem->chat_t[mem->chat_i] < GE_CHAT_WINDOW_MS) {     /* ô cũ nhất vẫn trong cửa sổ = đã đủ GE_CHAT_BURST tin */
        conn_reply_error(w, c, req, CQ_E_RATE_LIMITED, "chat rate limit: wait a few seconds");
        return;
    }
    mem->chat_t[mem->chat_i] = now;
    mem->chat_i = (mem->chat_i + 1) % GE_CHAT_BURST;
    GpChat msg;
    memset(&msg, 0, sizeof(msg));
    msg.team = mem->team; msg.user_id = mem->user_id; msg.at_s = (uint32_t)((now - m->game.start_ms) / 1000);
    snprintf(msg.name, sizeof(msg.name), "%s", mem->name);
    snprintf(msg.text, sizeof(msg.text), "%s", text);
    uint8_t b[320];
    size_t len = gp_pack_chat_message(b, sizeof(b), &msg);
    for (int i = 0; i < w->nconns; i++) {                          /* chỉ cùng đội; mã hóa một lần, gửi nhiều lần */
        Conn *o = w->conns[i];
        const Member *om = o->app;
        if (om && !o->dead && om->team == mem->team) send_one(o, CQ_CHAT_MESSAGE, o == c ? req : 0, b, len);   /* người gửi nhận bản đã chuẩn hóa làm ack */
    }
}

/* Đồng bộ lại: gửi snapshot hiện tại (đúng phiên bản công khai) và kho của đội cho đúng người yêu cầu. */
static void do_resync(Worker *w, Conn *c, uint32_t req) {
    Match *m = M(w);
    Member *mem = c->app;
    int64_t now = cq_now_ms();
    if (mem->last_resync_ms && now - mem->last_resync_ms < GE_RESYNC_MIN_MS) { conn_reply_error(w, c, req, CQ_E_RATE_LIMITED, "resync too frequent"); return; }
    mem->last_resync_ms = now;
    uint8_t sb[1024];
    send_one(c, CQ_GAME_SNAPSHOT, req, sb, pack_snapshot(&m->game, m->pub, now, sb, sizeof(sb)));
    send_inventory(w, c, mem->team - 1);
}

static void match_on_frame(Worker *w, Conn *c, const CqHeader *h, const uint8_t *pl) {
    Match *m = M(w);
    bool game_cmd = h->type == CQ_MOVE_REQUEST || h->type == CQ_INTERACT_REQUEST || h->type == CQ_QUIZ_ANSWER ||
                    h->type == CQ_SHOP_BUY_REQUEST || h->type == CQ_DEFENSE_BUILD_REQUEST || h->type == CQ_DEFENSE_REMOVE_REQUEST ||
                    h->type == CQ_ATTACK_REQUEST || h->type == CQ_CHAT_SEND || h->type == CQ_STATE_RESYNC_REQUEST;
    if (!game_cmd || !m->game_ok || !c->app) {
        conn_reply_error(w, c, h->request_id, CQ_E_BAD_STATE, "lobby commands are not available during a match");
        return;
    }
    advance(w);                                                   /* tick đến hạn xử lý trước lệnh này */
    if (c->dead) return;
    Member *me = c->app;
    if (h->request_id <= me->last_req) {                          /* id phải tăng dần: lệnh gửi lại/lặp không bao giờ được xử lý hai lần */
        conn_reply_error(w, c, h->request_id, CQ_E_DUPLICATE, "duplicate or out-of-order request id");
        return;
    }
    me->last_req = h->request_id;
    switch (h->type) {
    case CQ_MOVE_REQUEST: do_move(w, c, h->request_id, pl, h->payload_len); break;
    case CQ_INTERACT_REQUEST: do_interact(w, c, h->request_id, pl, h->payload_len); break;
    case CQ_SHOP_BUY_REQUEST: do_buy(w, c, h->request_id, pl, h->payload_len); break;
    case CQ_DEFENSE_BUILD_REQUEST: do_build(w, c, h->request_id, pl, h->payload_len, false); break;
    case CQ_DEFENSE_REMOVE_REQUEST: do_build(w, c, h->request_id, pl, h->payload_len, true); break;
    case CQ_ATTACK_REQUEST: do_attack(w, c, h->request_id, pl, h->payload_len); break;
    case CQ_CHAT_SEND: do_chat(w, c, h->request_id, pl, h->payload_len); break;
    case CQ_STATE_RESYNC_REQUEST: do_resync(w, c, h->request_id); break;
    default: do_answer(w, c, h->request_id, pl, h->payload_len); break;
    }
}

static void match_on_close(Worker *w, Conn *c) {
    Match *m = M(w);
    Member *mem = c->app;
    if (mem && m && m->game_ok) {
        game_set_connected(&m->game, mem->user_id, false);
        GpPlayerMoved pm = { ++m->pub, mem->user_id, 0, 0, 0 };
        const GamePlayer *p = game_player(&m->game, mem->user_id);
        if (p) { pm.x = p->x; pm.y = p->y; }
        uint8_t b[32];
        c->app = NULL;                                            /* không gửi lại cho chính kết nối đang đóng */
        broadcast(w, CQ_PLAYER_MOVED, b, gp_pack_player_moved(b, sizeof(b), &pm));
    }
    free(mem);
    c->app = NULL;
}

static void match_on_tick(Worker *w) {
    Match *m = M(w);
    if (!w->stopping && m->started && w->nconns == 0) { worker_begin_shutdown(w, "all players left"); return; }
    if (!w->stopping && !m->started && cq_now_ms() - m->born_ms > LB_MATCH_BOOT_MS) { worker_begin_shutdown(w, "hand-off never completed"); return; }
    if (!m->game_ok) return;
    advance(w);
    int64_t now = cq_now_ms();
    if (m->game.state == GS_RUNNING && now >= m->next_sync_ms) send_time_sync(w, now);
}

static int64_t match_next_deadline(Worker *w) {
    Match *m = M(w);
    if (!m || !m->game_ok) return 0;
    int64_t d = game_next_deadline(&m->game);
    if (m->game.state == GS_RUNNING && (d == 0 || m->next_sync_ms < d)) d = m->next_sync_ms;
    return d;
}

const WorkerOps match_ops = { match_init, match_fini, NULL, match_on_frame, match_on_close, match_on_ctl, match_on_tick, match_next_deadline };
