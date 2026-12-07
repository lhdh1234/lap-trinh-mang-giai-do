#ifndef CONQUEST_GAME_PROTO_H
#define CONQUEST_GAME_PROTO_H
/* Payload của các message Game Engine (Phase 4); khung/header dùng chung giao thức v1 (protocol.h). Big-endian.
 * "str" = u8 độ dài + byte. Client KHÔNG BAO GIỜ nhận đáp án đúng hay lời giải thích: QUIZ_DATA chỉ có câu hỏi + 4 phương án.
 *
 *   MOVE_REQUEST (C->S)   u8 x, u8 y                      MOVE_RESULT (S->C, trả lời)  u32 version, u8 x, u8 y
 *   PLAYER_MOVED (S->C)   u32 version, u32 user, u8 x, u8 y, u8 connected              (gửi cả cho người vừa đi)
 *   INTERACT_REQUEST (C->S) u8 res (0 gỗ, 1 đá, 2 sắt)    -> QUIZ_DATA (trả lời)
 *   QUIZ_DATA (S->C)      u32 session, u8 mine, u8 res, u16 question_id, str question, 4 x str option
 *   QUIZ_ANSWER (C->S)    u32 session, u8 choice (0..3)   -> QUIZ_RESULT (trả lời)
 *   QUIZ_RESULT (S->C)    u32 session, u8 correct, u8 status (0 không đổi, 1 đã cấp quyền, 2 đội đã có quyền), u8 mine, u8 res
 *   MINING_RIGHT_UPDATED  u32 version, u8 team, u8 mine, u8 res, u8 active
 *   RESOURCE_UPDATED      u32 version, u32 tick_no, 3 x 4 x u32 (đội 0..2 x gỗ, đá, sắt, vàng)
 *   MATCH_TIME_SYNC       u32 version, u8 state (1 chạy, 2 kết thúc), u32 remaining_ms, u32 next_tick_in_ms
 *   MATCH_FINISHED        u32 version, u32 ticks, u8 n, n x { u8 team (0..2), u8 castles, 4 x u32 tài nguyên } theo thứ hạng giảm dần (= MATCH_RESULT)
 *   GAME_SNAPSHOT         u32 version, u8 state, u32 remaining_ms, u32 next_tick_in_ms, u32 ticks, 3 x 4 x u32 tài nguyên,
 *                         3 x u32 bitmask quyền (bit = mine*3 + res), u8 n, n x { u32 user, u8 team, u8 x, u8 y, u8 connected, str name },
 *                         3 x { u8 owner (0 trung lập, 1..3), u8 item (0xFF không), u32 def, u32 castle_version }
 * Phase 5 (xem PROTOCOL.md): ITEM_CATALOG u8 n, n x { u8 id, u8 kind, u32 power, 3 x u32 cost, str name };
 *   SHOP_BUY_REQUEST u8 item, u16 qty -> SHOP_BUY_RESULT u8 item, u16 qty, u32 new_count; INVENTORY_STATE u8 n, n x u32 (chỉ gửi cho đội sở hữu);
 *   DEFENSE_BUILD_REQUEST u8 item / DEFENSE_REMOVE_REQUEST (rỗng) -> DEFENSE_BUILD_RESULT u8 castle, u8 item (0xFF = đã phá bỏ), u32 def;
 *   ATTACK_REQUEST u8 weapon -> ATTACK_RESULT u8 castle, u8 weapon, u8 destroyed, u32 atk, u32 def_before;
 *   CASTLE_STATE_UPDATED (broadcast) u32 version, u8 castle, u8 owner, u8 item, u32 def, u32 castle_version, u8 reason (0 xây, 1 phá bỏ, 2 bị phá, 3 bị chiếm)
 *   Quiz lâu đài dùng lại QUIZ_DATA/QUIZ_ANSWER/QUIZ_RESULT: mine = 6..8 (C1..C3), res = 0; QUIZ_RESULT.status 3 = đã chiếm lâu đài. */
#include "conquest/game_config.h"
#include "conquest/items.h"
#include "conquest/lobby_config.h"
#include "conquest/game_map.h"
#include "conquest/lobby_proto.h"

typedef struct { uint32_t user_id; uint8_t team, x, y, connected; char name[LB_USER_MAX + 1]; } GpPlayer;
/* owner: 0 = trung lập, 1..3 = đội; item: 0xFF = không có công trình. */
#define GP_NO_ITEM 0xFF
typedef struct { uint8_t owner, item; uint32_t def, cversion; } GpCastle;
typedef struct {
    uint32_t version, remaining_ms, next_tick_ms, ticks;
    uint8_t state;
    uint32_t res[LB_TEAMS][4];
    uint32_t rights[LB_TEAMS];
    uint8_t n;
    GpPlayer p[LB_ROOM_CAP];
    GpCastle castle[GM_CASTLES];
} GpSnapshot;
typedef struct { uint32_t version; uint8_t x, y; } GpMoveResult;
typedef struct { uint32_t version, user_id; uint8_t x, y, connected; } GpPlayerMoved;
typedef struct { uint32_t session; uint8_t mine, res; uint16_t question_id; char text[256]; char opt[4][128]; } GpQuiz;
typedef struct { uint32_t session; uint8_t correct, status, mine, res; } GpQuizResult;
typedef struct { uint32_t version; uint8_t team, mine, res, active; } GpRight;
typedef struct { uint32_t version, tick_no; uint32_t res[LB_TEAMS][4]; } GpResources;
typedef struct { uint32_t version, remaining_ms, next_tick_ms; uint8_t state; } GpTimeSync;
typedef struct { uint32_t version, ticks; uint8_t n; struct { uint8_t team, castles; uint32_t res[4]; } r[LB_TEAMS]; } GpFinished;   /* castles: số lâu đài giữ lúc kết thúc */
/* Phase 5. owner: 0 = trung lập, 1..3 = đội; item: 0xFF = không có công trình. */
typedef struct { uint8_t id, kind; uint32_t power, cost[3]; char name[16]; } GpItem;
typedef struct { uint8_t n; GpItem it[IT_COUNT]; } GpCatalog;
typedef struct { uint8_t item; uint16_t qty; uint32_t new_count; } GpBuyResult;
typedef struct { uint8_t n; uint32_t count[IT_COUNT]; } GpInventory;
typedef struct { uint8_t castle, item; uint32_t def; } GpBuildResult;                 /* item = 0xFF: công trình đã bị phá bỏ */
typedef struct { uint8_t castle, weapon, destroyed; uint32_t atk, def_before; } GpAttackResult;
enum { GP_CASTLE_BUILT = 0, GP_CASTLE_REMOVED, GP_CASTLE_DESTROYED, GP_CASTLE_CAPTURED };
typedef struct { uint32_t version; uint8_t castle, owner, item; uint32_t def, cversion; uint8_t reason; } GpCastleUpdate;

/* pack_*: độ dài payload, 0 nếu `cap` quá nhỏ. unpack_*: true nếu hợp lệ đúng từng byte. */
/* Xếp hạng TẠM THỜI (open item: tiêu chí xếp hạng chưa được xác nhận): vàng -> sắt -> đá -> gỗ, hòa thì theo số đội.
 * Một nơi duy nhất cho server (MATCH_FINISHED) và client (bảng xếp hạng lúc đang chơi). res[team][0..3] = gỗ, đá, sắt, vàng. */
void gp_rank(const uint32_t res[][4], int order[LB_TEAMS]);
size_t gp_pack_catalog(uint8_t *o, size_t cap, const GpCatalog *c);
bool gp_unpack_catalog(const uint8_t *p, size_t n, GpCatalog *c);
size_t gp_pack_buy_request(uint8_t *o, size_t cap, int item, int qty);
bool gp_unpack_buy_request(const uint8_t *p, size_t n, int *item, int *qty);
size_t gp_pack_buy_result(uint8_t *o, size_t cap, const GpBuyResult *x);
bool gp_unpack_buy_result(const uint8_t *p, size_t n, GpBuyResult *x);
size_t gp_pack_inventory(uint8_t *o, size_t cap, const GpInventory *x);
bool gp_unpack_inventory(const uint8_t *p, size_t n, GpInventory *x);
size_t gp_pack_build_result(uint8_t *o, size_t cap, const GpBuildResult *x);
bool gp_unpack_build_result(const uint8_t *p, size_t n, GpBuildResult *x);
size_t gp_pack_attack_result(uint8_t *o, size_t cap, const GpAttackResult *x);
bool gp_unpack_attack_result(const uint8_t *p, size_t n, GpAttackResult *x);
size_t gp_pack_castle_update(uint8_t *o, size_t cap, const GpCastleUpdate *x);
bool gp_unpack_castle_update(const uint8_t *p, size_t n, GpCastleUpdate *x);
size_t gp_pack_snapshot(uint8_t *o, size_t cap, const GpSnapshot *s);
bool gp_unpack_snapshot(const uint8_t *p, size_t n, GpSnapshot *s);
size_t gp_pack_move_request(uint8_t *o, size_t cap, int x, int y);
bool gp_unpack_move_request(const uint8_t *p, size_t n, int *x, int *y);
size_t gp_pack_move_result(uint8_t *o, size_t cap, const GpMoveResult *m);
bool gp_unpack_move_result(const uint8_t *p, size_t n, GpMoveResult *m);
size_t gp_pack_player_moved(uint8_t *o, size_t cap, const GpPlayerMoved *m);
bool gp_unpack_player_moved(const uint8_t *p, size_t n, GpPlayerMoved *m);
size_t gp_pack_quiz(uint8_t *o, size_t cap, const GpQuiz *q);
bool gp_unpack_quiz(const uint8_t *p, size_t n, GpQuiz *q);
size_t gp_pack_answer(uint8_t *o, size_t cap, uint32_t session, int choice);
bool gp_unpack_answer(const uint8_t *p, size_t n, uint32_t *session, int *choice);
size_t gp_pack_quiz_result(uint8_t *o, size_t cap, const GpQuizResult *r);
bool gp_unpack_quiz_result(const uint8_t *p, size_t n, GpQuizResult *r);
size_t gp_pack_right(uint8_t *o, size_t cap, const GpRight *r);
bool gp_unpack_right(const uint8_t *p, size_t n, GpRight *r);
size_t gp_pack_resources(uint8_t *o, size_t cap, const GpResources *r);
bool gp_unpack_resources(const uint8_t *p, size_t n, GpResources *r);
size_t gp_pack_time_sync(uint8_t *o, size_t cap, const GpTimeSync *t);
bool gp_unpack_time_sync(const uint8_t *p, size_t n, GpTimeSync *t);
size_t gp_pack_finished(uint8_t *o, size_t cap, const GpFinished *f);
bool gp_unpack_finished(const uint8_t *p, size_t n, GpFinished *f);

/* Phase 6 (xem PROTOCOL.md): CHAT_SEND (C->S) str text; CHAT_MESSAGE (S->C, chỉ cho đội của người gửi) u8 team, u32 user, u32 giây từ đầu trận, str name, str text.
 * STATE_RESYNC_REQUEST (C->S, rỗng) -> GAME_SNAPSHOT (trả lời, cùng request_id) + INVENTORY_STATE của đội. */
typedef struct { uint8_t team; uint32_t user_id, at_s; char name[LB_USER_MAX + 1]; char text[GE_CHAT_MAX_BYTES + 1]; } GpChat;
bool gp_chat_text_ok(const char *s, size_t n);
size_t gp_pack_chat_send(uint8_t *o, size_t cap, const char *text);
bool gp_unpack_chat_send(const uint8_t *p, size_t n, char *text, size_t cap);   /* cap >= GE_CHAT_MAX_BYTES + 1 */
size_t gp_pack_chat_message(uint8_t *o, size_t cap, const GpChat *m);
bool gp_unpack_chat_message(const uint8_t *p, size_t n, GpChat *m);
#endif
