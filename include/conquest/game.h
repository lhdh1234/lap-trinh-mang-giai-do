#ifndef CONQUEST_GAME_H
#define CONQUEST_GAME_H
/* Game Engine (Phase 4): trạng thái và luật của MỘT trận. Thuần logic: không socket, không ncurses, không đọc đồng hồ.
 * Mọi hàm nhận `now_ms` (CLOCK_MONOTONIC của Match Worker, hoặc đồng hồ giả trong test), nên timer kiểm thử được
 * mà không cần chờ 30 giây hay 4 giờ. Server là nguồn xác thực: client chỉ gửi yêu cầu, engine quyết định.
 * Phase 5 (chiếm lâu đài, vàng, vũ khí, phòng thủ, combat) CHƯA có: `castle[]` chỉ là chỗ chuẩn bị dữ liệu. */
#include "conquest/game_config.h"
#include "conquest/game_map.h"
#include "conquest/lobby_config.h"
#include "conquest/qbank.h"

typedef enum { RES_WOOD = 0, RES_STONE, RES_IRON, RES_GOLD, RES_COUNT } ResId;
typedef enum { GS_RUNNING = 1, GS_FINISHED = 2 } GameState;
typedef enum {
    GE_OK = 0, GE_E_FINISHED, GE_E_NOT_PLAYER, GE_E_BAD_MOVE, GE_E_COOLDOWN, GE_E_NO_MINE, GE_E_BAD_RES,
    GE_E_NO_QUIZ, GE_E_HAVE_RIGHT, GE_E_RIGHT_LIMIT, GE_E_BAD_CHOICE
} GameErr;

typedef struct { int64_t tick_ms, match_ms, move_cooldown_ms; } GameParams;
typedef struct { uint32_t user_id; uint8_t team; char name[LB_USER_MAX + 1]; } GameMember;

typedef struct {
    uint32_t user_id;
    char name[LB_USER_MAX + 1];
    uint8_t team;                       /* 1..LB_TEAMS */
    uint8_t x, y;
    bool connected;
    int64_t last_move_ms;
    uint32_t quiz_session;              /* 0 = không có phiên đang mở */
    uint8_t quiz_mine, quiz_res;
} GamePlayer;

typedef struct { bool held; int64_t since_ms; } GameRight;       /* quyền khai thác của (đội, mỏ, loại) */
typedef struct { int8_t owner; uint32_t def, gold_per_tick; uint16_t question; } GameCastle;   /* chỉ chuẩn bị cho Phase 5 */

typedef struct Game {
    GameParams p;
    const QBank *bank;
    uint32_t match_id, version, next_session, ticks_done;
    GameState state;
    int64_t start_ms, end_ms, next_tick_ms;
    GamePlayer pl[LB_ROOM_CAP];
    int npl;
    uint32_t res[LB_TEAMS][RES_COUNT];
    GameRight right[LB_TEAMS][GM_MINES][GE_MINE_RES];
    int rights_count[LB_TEAMS];
    uint16_t mine_q[GM_MINES][GE_MINE_RES];        /* câu hỏi hiện hành của từng (mỏ, loại): gỗ = dễ, đá/sắt = trung bình */
    GameCastle castle[GM_CASTLES];                 /* mỗi lâu đài đã được gán sẵn một câu hỏi khó (Phase 5 sẽ dùng) */
    uint32_t qused[QB_N_TOTAL];                    /* số lần mỗi câu đã được gán: ưu tiên câu ít dùng nhất */
    uint32_t rng;
} Game;

typedef struct { const Question *question; uint32_t session; uint8_t mine, res; } GameQuiz;
typedef struct { bool correct, granted; uint8_t mine, res; } GameAnswer;
typedef struct { uint32_t ticks; bool finished_now; } GameAdv;

void game_params_default(GameParams *p);
/* members: người chơi từ Lobby (user, team, tên). Trả 0 hoặc -1 (ngân hàng câu hỏi không đủ). Mọi người xuất phát ở giữa bản đồ. */
int game_init(Game *g, const QBank *bank, const GameParams *p, uint32_t match_id, uint32_t seed, int64_t now_ms,
              const GameMember *members, int n);
/* Xử lý các tick đến hạn và hết giờ. Luôn gọi trước khi áp một lệnh. */
void game_advance(Game *g, int64_t now_ms, GameAdv *out);
GameErr game_move(Game *g, uint32_t user, int tx, int ty, int64_t now_ms);
GameErr game_interact(Game *g, uint32_t user, int res, int64_t now_ms, GameQuiz *out);
GameErr game_answer(Game *g, uint32_t user, uint32_t session, int choice, int64_t now_ms, GameAnswer *out);
void game_set_connected(Game *g, uint32_t user, bool connected);
GamePlayer *game_player(Game *g, uint32_t user);
/* Thứ hạng tạm thời: vàng, sắt, đá giảm dần, tiêu chí 4 = gỗ (open item), hòa thì đội nhỏ hơn đứng trước. order[0] = hạng nhất (chỉ số đội 0..). */
void game_rank(const Game *g, int order[LB_TEAMS]);
int64_t game_next_deadline(const Game *g);        /* tick kế tiếp hoặc hạn trận, 0 nếu đã kết thúc */
int64_t game_remaining_ms(const Game *g, int64_t now_ms);
const char *game_err_text(GameErr e);
uint32_t game_yield(int res);                      /* sản lượng mỗi chu kỳ của loại tài nguyên 0..2 */
#endif
