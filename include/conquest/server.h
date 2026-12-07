#ifndef CONQUEST_SERVER_H
#define CONQUEST_SERVER_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "conquest/net_config.h"
#include "conquest/lobby_config.h"

/* MODE_LOBBY (default): clients land in one Lobby Worker (login, rooms, teams) which later hands whole rooms to
 * freshly forked Match Workers. MODE_ECHO: the Phase 2 behaviour (mock match workers answering HELLO/PING/ECHO),
 * kept for the Phase 2 regression tests, the stress tool and the fork/poll/SCM_RIGHTS demo. */
typedef enum { MODE_LOBBY = 0, MODE_ECHO } ServerMode;

typedef struct {
    char bind_ip[16];
    uint16_t port;                 /* 0 = pick a free port (printed on stdout) */
    int backlog;
    int max_clients, max_workers, per_worker;
    int handshake_ms, idle_ms, stall_ms, worker_idle_ms, shutdown_ms;
    char log_dir[256];             /* per-worker log files; empty = stderr */
    ServerMode mode;
    char dev_user[24];             /* tên tài khoản được phép "Start (test)" bỏ qua điều kiện đủ người; rỗng = tắt (mặc định) */
    char db_path[256];             /* accounts database (MODE_LOBBY) */
    bool pw_fast;                  /* minimum Argon2id cost: TESTS ONLY */
    int auth_fail_limit, auth_window_ms, auth_block_ms, register_limit;
    int match_init_ms;             /* how long the supervisor waits for a new match worker to report READY */
    /* Phase 4: Game Engine. 0 = mặc định của game_config.h; chỉ test mới đổi (chu kỳ/giờ trận rút ngắn để khỏi chờ 4 giờ). */
    int tick_ms, match_ms, move_cooldown_ms;
    char qbank_path[256];          /* file ngân hàng câu hỏi (MODE_LOBBY) */
} ServerConfig;

typedef enum { WR_ECHO = 0, WR_LOBBY, WR_MATCH } WorkerRole;
typedef struct {
    WorkerRole role;
    uint32_t id;                   /* match id (WR_ECHO / WR_MATCH); 0 for the lobby */
    uint32_t room_id;              /* WR_MATCH: the lobby room this match was started from */
    int capacity;                  /* maximum simultaneous connections */
} WorkerSpec;

void server_config_defaults(ServerConfig *cfg);
/* Nạp và kiểm tra ngân hàng 100 câu (đúng 40/40/20). Gọi trong tiến trình cha trước khi fork. 0 hoặc -1. */
int match_bank_load(const char *path, char *err, size_t errcap);
/* Main server: listener + worker management. Returns the process exit code. */
int supervisor_run(const ServerConfig *cfg);
/* A worker process (runs in the forked child). ctl_fd is the supervisor control socket. Returns the exit code. */
int worker_run(const ServerConfig *cfg, const WorkerSpec *spec, int ctl_fd);
#endif
