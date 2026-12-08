#ifndef CONQUEST_CLIENT_MODEL_H
#define CONQUEST_CLIENT_MODEL_H
/* Client-side view of what the SERVER says: login state, room list, current room, match identity. No ncurses and
 * no game rules here: the model only mirrors server messages and builds requests. The Terminal UI and the
 * integration tests both drive the server through this module, so tests exercise the same code the UI uses.
 * Nothing in this model is authoritative: it is rebuilt from server frames, never decided locally. */
#include "conquest/game_proto.h"
#include "conquest/lobby_proto.h"
#include "conquest/netclient.h"

typedef struct {
    NetClient nc;
    bool connected;                    /* WELCOME received */
    bool closed;                       /* connection ended (reason in nc.error) */
    /* account */
    bool logged_in;                       /* có guest session (đã được server cấp Player ID) */
    uint32_t user_id;
    char username[LB_USER_MAX + 1];
    /* lobby */
    LbRoomInfo rooms[LB_MAX_ROOMS];
    int nrooms;
    unsigned room_list_updates;        /* counts ROOM_LIST frames, handy to see pushes */
    /* room */
    bool in_room;
    LbRoomState room;
    unsigned room_updates;
    /* match */
    bool match_started, have_bootstrap;
    LbMatchStarted match;
    LbBootstrap boot;
    /* game (Phase 4): bản sao dữ liệu server gửi; không có luật chơi ở đây */
    bool have_snapshot, have_quiz, have_finished;
    GpSnapshot snap;                   /* vị trí/tài nguyên/quyền hiện biết; PLAYER_MOVED, RESOURCE_UPDATED, RIGHT_UPDATED cập nhật tại chỗ */
    int64_t time_at_ms;                /* thời điểm nhận remaining_ms/next_tick_ms gần nhất (đồng hồ client) */
    GpQuiz quiz;                       /* câu hỏi đang mở (chưa có đáp án) */
    GpQuizResult quiz_result;
    unsigned quiz_results;
    GpFinished finished;
    unsigned moved_n, resources_n, rights_n, sync_n, finished_n, snapshot_n;
    /* Phase 5: dữ liệu server gửi. Catalog đến từ server (không có bản sao riêng ở client); không trừ tiền/kho cục bộ. */
    bool have_catalog, have_inventory;
    GpCatalog catalog;
    GpInventory inventory;             /* kho của ĐỘI mình (server chỉ gửi cho đội sở hữu) */
    GpBuyResult buy_result;
    GpBuildResult build_result;
    GpAttackResult attack_result;
    GpCastleUpdate castle_update;      /* thay đổi lâu đài gần nhất */
    unsigned catalog_n, inventory_n, buy_n, build_n, attack_n, castle_n;
    char log[8][112];                  /* Match Log: dòng mới nhất ở cuối; dựng từ chênh lệch tài nguyên và sự kiện quyền */
    /* Phase 6: đồng bộ. pub = phiên bản công khai mới nhất đã áp dụng; sự kiện cũ (<= pub) bị bỏ, nhảy cóc (> pub+1) báo cần đồng bộ lại. */
    uint32_t pub;
    unsigned ver_gaps, ver_stale, resyncs;    /* thống kê: lần phát hiện lệch, sự kiện cũ bị bỏ, snapshot đồng bộ lại đã áp dụng */
    bool need_resync;
    int64_t last_resync_ms;
    GpChat chat[GE_CHAT_HISTORY];             /* chat đội, mới nhất ở cuối; lịch sử có giới hạn */
    int nchat;
    unsigned chat_n;
    bool log_tick[8];                  /* dòng log là sản lượng/tick (không phải sự kiện) */
    int nlog;
    unsigned log_n, event_log_n;       /* event_log_n: số dòng KHÔNG phải tick */
    /* replies */
    uint32_t reply_req;                /* request id of the latest reply (0 = unsolicited) */
    uint8_t reply_type;                /* CQ_OK / CQ_ERROR / CQ_GUEST_JOINED / CQ_ROOM_STATE / CQ_ROOM_LIST ... */
    int error_code;                    /* CqErrorCode of the latest ERROR */
    char error_text[CQ_ERROR_TEXT_MAX + 1];
    char event_text[256];              /* latest SERVER_EVENT / DISCONNECT text */
    uint8_t event_code;
    unsigned event_n;                  /* SERVER_EVENT frames received (lets the UI notice a new one) */
    unsigned events_seen;
    int64_t last_ping_ms;              /* keep-alive bookkeeping for the UI loop */
    uint64_t pong_log[1024];           /* tokens of received PONGs in arrival order (used by the hand-off tests) */
    unsigned pong_n;
    uint32_t pong_req_last;
} Client;

int cl_connect(Client *c, const char *ip, uint16_t port, const char *hello_name, int timeout_ms);
void cl_close(Client *c, bool say_bye);
int cl_fd(const Client *c);
short cl_events(const Client *c);
/* I/O after poll(): returns 0, or -1 once the connection is closed. Every received frame updates the model. */
int cl_pump(Client *c, short revents);
/* Blocks (poll slices) until `req` was answered. Returns the reply type (CQ_OK, CQ_ERROR, ...), 0 on timeout, -1 if closed. */
int cl_wait_reply(Client *c, uint32_t req, int timeout_ms);
/* Blocks until pred(c, arg) is true. Returns 1, 0 on timeout, -1 if closed first. */
int cl_wait_until(Client *c, int (*pred)(const Client *, void *), void *arg, int timeout_ms);
/* Sends PING when nothing was sent for a while so that the server's idle timeout never fires on a quiet screen. */
void cl_keepalive(Client *c, int every_ms);

/* Each returns the request id (0 = could not queue). */
uint32_t cl_join_guest(Client *c, const char *name);   /* GUEST_JOIN: xin vào Lobby với nickname */
uint32_t cl_guest_leave(Client *c);
uint32_t cl_list_rooms(Client *c);
uint32_t cl_create_room(Client *c, const char *name);
uint32_t cl_join_room(Client *c, uint32_t room_id);
uint32_t cl_leave_room(Client *c);
uint32_t cl_join_team(Client *c, int team);
uint32_t cl_leave_team(Client *c);
uint32_t cl_ready(Client *c, bool ready);
uint32_t cl_start_match(Client *c);
uint32_t cl_start_match_test(Client *c);   /* chỉ có tác dụng nếu server chạy --dev-user <tên bạn> */
/* Game: vị trí đích do client đề xuất, server kiểm tra. res: 0 gỗ, 1 đá, 2 sắt. choice: 0..3. */
uint32_t cl_move(Client *c, int x, int y);
uint32_t cl_interact(Client *c, int res);
uint32_t cl_answer(Client *c, int choice);
/* Phase 5. item: id trong ITEM_CATALOG do server gửi. Server xác thực toàn bộ; thất bại trả CQ_ERROR có mã rõ ràng. */
uint32_t cl_buy(Client *c, int item, int qty);
uint32_t cl_build(Client *c, int item);
uint32_t cl_remove_defense(Client *c);
uint32_t cl_attack(Client *c, int weapon);
uint32_t cl_chat(Client *c, const char *text);            /* chat đội (server kiểm tra nội dung/tốc độ) */
uint32_t cl_resync(Client *c);                            /* xin snapshot mới; trả lời thay thế toàn bộ trạng thái một lần */
void cl_service(Client *c);                               /* gọi mỗi vòng lặp UI: tự gửi yêu cầu đồng bộ lại khi đã phát hiện lệch */
/* Tên vật phẩm theo catalog server đã gửi ("?" nếu chưa có). */
const char *cl_item_name(const Client *c, int item);
/* Vị trí đã biết của người chơi `user_id` (NULL nếu không có). */
const GpPlayer *cl_game_player(const Client *c, uint32_t user_id);
/* Thời gian còn lại ước lượng (ms) = giá trị server gửi trừ thời gian trôi qua; 0 khi đã kết thúc. */
int64_t cl_remaining_ms(const Client *c, int64_t now_ms);
/* Convenience for tests: send, wait for the reply, return its type. */
int cl_call(Client *c, uint32_t req, int timeout_ms);
#endif
