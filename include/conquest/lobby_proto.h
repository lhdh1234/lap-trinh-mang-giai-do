#ifndef CONQUEST_LOBBY_PROTO_H
#define CONQUEST_LOBBY_PROTO_H
/* Payload layouts of the Phase 3 messages (header/framing: protocol.h). All integers big-endian.
 * A "str" is u8 length + that many bytes (no terminator). Shared by server, client and tests.
 *
 *   REGISTER / LOGIN   str username, str password
 *   AUTH_OK            u32 user_id, str username
 *   OK                 u8 type of the request that succeeded
 *   LIST_ROOMS         (empty)               ROOM_LIST   u16 count, count x { u32 id, u8 state, u8 players, u8 cap, str name, str host }
 *   CREATE_ROOM        str name              JOIN_ROOM   u32 room_id
 *   JOIN_TEAM          u8 team (1..LB_TEAMS) LEAVE_ROOM / LEAVE_TEAM / READY / NOT_READY / START_MATCH / LOGOUT: empty
 *   ROOM_STATE         u32 id, u8 state, u8 cap, u32 host_user_id, u32 match_id, str name,
 *                      u8 n, n x { u32 user_id, u8 team (0 = none), u8 ready, str name }
 *   MATCH_STARTED      u32 match_id, u32 room_id, u32 worker_pid, u32 user_id, u8 team, str username
 *   MATCH_BOOTSTRAP    u32 match_id, u8 n, n x { u32 user_id, u8 team, u8 x, u8 y, str name }   (mock snapshot)
 *   SERVER_EVENT       u8 code, str text
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "conquest/lobby_config.h"
#include "conquest/net_config.h"

typedef enum { LB_ROOM_WAITING = 0, LB_ROOM_STARTING, LB_ROOM_IN_GAME } LbRoomPhase;
typedef enum { LB_EVT_HOST_CHANGED = 1, LB_EVT_START_FAILED, LB_EVT_KICKED, LB_EVT_INFO } LbEvent;

typedef struct { uint32_t id; uint8_t state, players, cap; char name[LB_ROOM_NAME_MAX + 1], host[LB_USER_MAX + 1]; } LbRoomInfo;
typedef struct { uint32_t user_id; uint8_t team, ready; char name[LB_USER_MAX + 1]; } LbMember;
typedef struct {
    uint32_t id, host_user, match_id;
    uint8_t state, cap, n;
    char name[LB_ROOM_NAME_MAX + 1];
    LbMember m[LB_ROOM_CAP];
} LbRoomState;
typedef struct { uint32_t match_id, room_id, worker_pid, user_id; uint8_t team; char username[LB_USER_MAX + 1]; } LbMatchStarted;
typedef struct { uint32_t user_id; uint8_t team, x, y; char name[LB_USER_MAX + 1]; } LbPlayer;
typedef struct { uint32_t match_id; uint8_t n; LbPlayer p[LB_ROOM_CAP]; } LbBootstrap;

/* Input rules. Used by the server to validate and by the client for early feedback. */
/* Nickname: cắt khoảng trắng đầu/cuối, UTF-8 hợp lệ (chỉ BMP), 3..20 ký tự, chỉ chữ (Latin, Latin mở rộng/tiếng Việt, Hy Lạp, Cyrillic),
 * chữ số, '_', '-' và dấu cách; không ký tự điều khiển/ANSI/bidi. Ghi tên đã chuẩn hóa vào out (LB_USER_MAX + 1 byte). */
bool lb_normalize_name(const char *in, size_t len, char out[LB_USER_MAX + 1]);
/* Khóa so sánh tên: không phân biệt hoa/thường với ASCII, Latin-1 và chữ Việt (Đ/đ, Ạ/ạ ...). Hai tên cùng khóa = trùng tên. */
void lb_name_key(const char *name, char key[LB_USER_MAX + 1]);
bool lb_valid_room_name(const char *s, size_t len);  /* LB_ROOM_NAME_MIN..MAX, no control characters */

/* Every pack function returns the payload length, or 0 if `cap` is too small / a field is too long. */
size_t lb_pack_guest_join(uint8_t *out, size_t cap, const char *name);                                  /* GUEST_JOIN: str nickname */
bool lb_unpack_guest_join(const uint8_t *p, size_t n, char name[LB_USER_MAX + 1], size_t *len);
size_t lb_pack_guest_joined(uint8_t *out, size_t cap, uint32_t player_id, const char *name);           /* GUEST_JOINED: u32 player_id + str name */
bool lb_unpack_guest_joined(const uint8_t *p, size_t n, uint32_t *player_id, char name[LB_USER_MAX + 1]);
size_t lb_pack_room_list(uint8_t *out, size_t cap, const LbRoomInfo *rooms, int count);
/* Returns the number of rooms decoded (<= max), or -1 if malformed. */
int lb_unpack_room_list(const uint8_t *p, size_t n, LbRoomInfo *rooms, int max);
size_t lb_pack_room_state(uint8_t *out, size_t cap, const LbRoomState *r);
bool lb_unpack_room_state(const uint8_t *p, size_t n, LbRoomState *r);
size_t lb_pack_match_started(uint8_t *out, size_t cap, const LbMatchStarted *m);
bool lb_unpack_match_started(const uint8_t *p, size_t n, LbMatchStarted *m);
size_t lb_pack_bootstrap(uint8_t *out, size_t cap, const LbBootstrap *b);
bool lb_unpack_bootstrap(const uint8_t *p, size_t n, LbBootstrap *b);
size_t lb_pack_event(uint8_t *out, size_t cap, uint8_t code, const char *text);
bool lb_unpack_event(const uint8_t *p, size_t n, uint8_t *code, char *text, size_t text_cap);
size_t lb_pack_create_room(uint8_t *out, size_t cap, const char *name);
bool lb_unpack_create_room(const uint8_t *p, size_t n, char name[LB_ROOM_NAME_MAX + 1]);
size_t lb_pack_u32(uint8_t *out, size_t cap, uint32_t v);     /* JOIN_ROOM */
#endif
