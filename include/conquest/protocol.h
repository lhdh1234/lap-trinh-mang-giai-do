#ifndef CONQUEST_PROTOCOL_H
#define CONQUEST_PROTOCOL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "conquest/net_config.h"

/* Frame = 12-byte header + payload. All integers are big-endian (see docs/PROTOCOL.md).
 *   0  u16 magic (0x4351)   2 u8 version   3 u8 type   4 u32 request_id   8 u32 payload_length */
/* Types 1-7: transport (Phase 2). Types 8-26: authentication, lobby, rooms, teams and match start (Phase 3);
 * their payload layouts live in lobby_proto.h. */
typedef enum {
    CQ_HELLO = 1, CQ_WELCOME, CQ_PING, CQ_PONG, CQ_ECHO, CQ_ERROR, CQ_DISCONNECT,
    CQ_RESERVED_8, CQ_GUEST_JOIN, CQ_GUEST_LEAVE, CQ_GUEST_JOINED, CQ_OK,   /* 8 = (cũ: REGISTER) đã bỏ; 9 = (cũ: LOGIN); 10 = (cũ: LOGOUT); 11 = (cũ: AUTH_OK) */
    CQ_LIST_ROOMS, CQ_ROOM_LIST, CQ_CREATE_ROOM, CQ_JOIN_ROOM, CQ_LEAVE_ROOM, CQ_ROOM_STATE,
    CQ_JOIN_TEAM, CQ_LEAVE_TEAM, CQ_READY, CQ_NOT_READY, CQ_START_MATCH,
    CQ_MATCH_STARTED, CQ_MATCH_BOOTSTRAP, CQ_SERVER_EVENT,
    /* Phase 4: Game Engine (payload: game_proto.h) */
    CQ_GAME_SNAPSHOT, CQ_MOVE_REQUEST, CQ_MOVE_RESULT, CQ_PLAYER_MOVED, CQ_INTERACT_REQUEST, CQ_QUIZ_DATA,
    CQ_QUIZ_ANSWER, CQ_QUIZ_RESULT, CQ_MINING_RIGHT_UPDATED, CQ_RESOURCE_UPDATED, CQ_MATCH_TIME_SYNC, CQ_MATCH_FINISHED,
    /* Phase 5: lâu đài, Shop, kho, phòng thủ, tấn công (payload: game_proto.h). MATCH_RESULT = MATCH_FINISHED mở rộng. */
    CQ_ITEM_CATALOG, CQ_SHOP_BUY_REQUEST, CQ_SHOP_BUY_RESULT, CQ_INVENTORY_STATE, CQ_DEFENSE_BUILD_REQUEST,
    CQ_DEFENSE_BUILD_RESULT, CQ_DEFENSE_REMOVE_REQUEST, CQ_ATTACK_REQUEST, CQ_ATTACK_RESULT, CQ_CASTLE_STATE_UPDATED,
    /* Phase 6: chat đội, đồng bộ lại trạng thái */
    CQ_CHAT_SEND, CQ_CHAT_MESSAGE, CQ_STATE_RESYNC_REQUEST,
    CQ_TYPE_MAX = CQ_STATE_RESYNC_REQUEST
} CqType;

typedef enum {
    CQ_E_BAD_FRAME = 1, CQ_E_UNSUPPORTED_VERSION, CQ_E_BAD_TYPE, CQ_E_TOO_LARGE, CQ_E_BAD_PAYLOAD,
    CQ_E_BAD_STATE, CQ_E_TIMEOUT, CQ_E_SERVER_FULL, CQ_E_SLOW_CLIENT, CQ_E_SHUTDOWN,
    /* Phase 3: command errors. These do NOT close the connection (request_id = the failed request). */
    CQ_E_NO_SESSION, CQ_E_ALREADY_JOINED, CQ_E_RESERVED_A, CQ_E_NAME_ALREADY_IN_USE,
    CQ_E_INVALID_INPUT, CQ_E_RATE_LIMITED, CQ_E_RESERVED_B,
    CQ_E_ROOM_NOT_FOUND, CQ_E_ROOM_FULL, CQ_E_ROOM_IN_GAME, CQ_E_ALREADY_IN_ROOM, CQ_E_NOT_IN_ROOM,
    CQ_E_NOT_HOST, CQ_E_TEAM_FULL, CQ_E_INVALID_TEAM, CQ_E_START_CONDITION, CQ_E_NEED_TEAM,
    CQ_E_ROOM_LIMIT, CQ_E_MATCH_FAILED, CQ_E_INTERNAL,
    /* Phase 4: lỗi lệnh game (cũng không đóng kết nối) */
    CQ_E_GAME_OVER, CQ_E_BAD_MOVE, CQ_E_NO_MINE, CQ_E_NO_QUIZ, CQ_E_HAVE_RIGHT, CQ_E_RIGHT_LIMIT,
    /* Phase 5 */
    CQ_E_NO_CASTLE, CQ_E_OWN_CASTLE, CQ_E_DEFENDED, CQ_E_NO_DEFENSE, CQ_E_NO_ITEM, CQ_E_FUNDS, CQ_E_HAS_DEFENSE,
    CQ_E_NOT_OWNER, CQ_E_INV_FULL, CQ_E_DUPLICATE
} CqErrorCode;

typedef struct { uint8_t version, type; uint32_t request_id, payload_len; } CqHeader;
typedef enum { CQ_PARSE_OK = 0, CQ_PARSE_NEED_MORE, CQ_PARSE_BAD_MAGIC, CQ_PARSE_BAD_VERSION, CQ_PARSE_BAD_TYPE, CQ_PARSE_TOO_LARGE } CqParse;

static inline void cq_put_u32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static inline uint32_t cq_get_u32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static inline void cq_put_u16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static inline uint16_t cq_get_u16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

void cq_header_encode(uint8_t out[CQ_HDR_LEN], uint8_t type, uint32_t request_id, uint32_t payload_len);
/* Decodes as soon as enough bytes exist; rejects a wrong magic after 1-2 bytes and an oversize length
 * without waiting for the payload. Fewer than 12 valid bytes so far => CQ_PARSE_NEED_MORE. */
CqParse cq_header_decode(const uint8_t *buf, size_t len, CqHeader *out);
/* Per-type payload shape check (server and client both use it). */
bool cq_payload_valid(uint8_t type, const uint8_t *payload, size_t len);
CqErrorCode cq_error_for_parse(CqParse p);
const char *cq_type_name(uint8_t type);

/* Whole frame into a flat buffer (tests, tools). Returns bytes written or 0 if cap is too small / payload too big. */
size_t cq_encode_frame(uint8_t *out, size_t cap, uint8_t type, uint32_t request_id, const uint8_t *payload, size_t plen);

/* Payload codecs. WELCOME: u32 session, u32 match_id, u32 worker_pid. ERROR: u16 code + UTF-8 text. */
#define CQ_WELCOME_LEN 12
void cq_welcome_pack(uint8_t out[CQ_WELCOME_LEN], uint32_t session, uint32_t match_id, uint32_t worker_pid);
void cq_welcome_unpack(const uint8_t *p, uint32_t *session, uint32_t *match_id, uint32_t *worker_pid);
size_t cq_error_pack(uint8_t *out, size_t cap, uint16_t code, const char *text);
#endif
