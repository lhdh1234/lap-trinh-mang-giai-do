#include "conquest/protocol.h"
#include "conquest/lobby_config.h"
#include "conquest/game_config.h"
#include <string.h>

void cq_header_encode(uint8_t out[CQ_HDR_LEN], uint8_t type, uint32_t request_id, uint32_t payload_len) {
    cq_put_u16(out, CQ_MAGIC);
    out[2] = CQ_VERSION;
    out[3] = type;
    cq_put_u32(out + 4, request_id);
    cq_put_u32(out + 8, payload_len);
}

CqParse cq_header_decode(const uint8_t *buf, size_t len, CqHeader *out) {
    /* Reject garbage early: the first two bytes must be the magic. */
    if (len >= 1 && buf[0] != (CQ_MAGIC >> 8)) return CQ_PARSE_BAD_MAGIC;
    if (len >= 2 && buf[1] != (CQ_MAGIC & 0xff)) return CQ_PARSE_BAD_MAGIC;
    if (len >= 3 && buf[2] != CQ_VERSION) return CQ_PARSE_BAD_VERSION;
    if (len >= 4 && (buf[3] < 1 || buf[3] > CQ_TYPE_MAX)) return CQ_PARSE_BAD_TYPE;
    if (len < CQ_HDR_LEN) return CQ_PARSE_NEED_MORE;
    out->version = buf[2];
    out->type = buf[3];
    out->request_id = cq_get_u32(buf + 4);
    out->payload_len = cq_get_u32(buf + 8);
    if (out->payload_len > CQ_MAX_PAYLOAD) return CQ_PARSE_TOO_LARGE;
    return CQ_PARSE_OK;
}

static bool printable(const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) if (p[i] < 0x20 || p[i] == 0x7f) return false;
    return true;
}

bool cq_payload_valid(uint8_t type, const uint8_t *payload, size_t len) {
    switch (type) {
    case CQ_HELLO:      return len >= 1 && len <= CQ_NAME_MAX && printable(payload, len);
    case CQ_WELCOME:    return len == CQ_WELCOME_LEN;
    case CQ_PING:
    case CQ_PONG:       return len == 8;                       /* opaque token, echoed back */
    case CQ_ECHO:       return len <= CQ_MAX_PAYLOAD;
    case CQ_ERROR:      return len >= 2 && len <= 2 + CQ_ERROR_TEXT_MAX;
    case CQ_DISCONNECT: return len <= CQ_DISCONNECT_MAX;
    /* Phase 3: only cheap size checks here; the field-level parse is lobby_proto.c and fails with INVALID_INPUT. */
    case CQ_RESERVED_8: return false;                         /* REGISTER đã bị loại bỏ */
    case CQ_GUEST_JOIN: return len >= 2 && len <= 1 + LB_USER_MAX;
    case CQ_GUEST_LEAVE: case CQ_LIST_ROOMS: case CQ_LEAVE_ROOM: case CQ_LEAVE_TEAM:
    case CQ_READY: case CQ_NOT_READY: return len == 0;
    case CQ_START_MATCH: return len <= 1;                     /* 1 byte = cờ "start test" (chỉ có tác dụng với --dev-user) */
    case CQ_GUEST_JOINED: return len >= 5 && len <= 5 + LB_USER_MAX;
    case CQ_OK:         return len == 1;
    case CQ_ROOM_LIST:  return len >= 2;
    case CQ_CREATE_ROOM: return len >= 1 && len <= 1 + LB_ROOM_NAME_MAX;
    case CQ_JOIN_ROOM:  return len == 4;
    case CQ_JOIN_TEAM:  return len == 1;
    case CQ_ROOM_STATE: case CQ_MATCH_STARTED: case CQ_MATCH_BOOTSTRAP: return len >= 4;
    case CQ_SERVER_EVENT: return len >= 1;
    case CQ_GAME_SNAPSHOT: return len >= 78;
    case CQ_MOVE_REQUEST: return len == 2;
    case CQ_MOVE_RESULT: return len == 6;
    case CQ_PLAYER_MOVED: return len == 11;
    case CQ_INTERACT_REQUEST: return len == 1;
    case CQ_QUIZ_DATA: return len >= 13 && len <= 12 + 5 * 256;
    case CQ_QUIZ_ANSWER: return len == 5;
    case CQ_QUIZ_RESULT: return len == 8;
    case CQ_MINING_RIGHT_UPDATED: return len == 8;
    case CQ_RESOURCE_UPDATED: return len == 8 + 12 * 4;
    case CQ_MATCH_TIME_SYNC: return len == 13;
    case CQ_MATCH_FINISHED: return len >= 9;
    case CQ_ITEM_CATALOG: return len >= 1 && len <= 1 + 255 * 24;
    case CQ_SHOP_BUY_REQUEST: return len == 3;
    case CQ_SHOP_BUY_RESULT: return len == 7;
    case CQ_INVENTORY_STATE: return len >= 1 && len <= 1 + 4 * 32;
    case CQ_DEFENSE_BUILD_REQUEST: case CQ_ATTACK_REQUEST: return len == 1;
    case CQ_DEFENSE_BUILD_RESULT: return len == 6;
    case CQ_DEFENSE_REMOVE_REQUEST: return len == 0;
    case CQ_ATTACK_RESULT: return len == 11;
    case CQ_CASTLE_STATE_UPDATED: return len == 16;
    case CQ_CHAT_SEND: return len >= 1 && len <= 256;                 /* chi tiết (độ dài/UTF-8/điều khiển) do server kiểm tra và trả INVALID_INPUT, không đóng kết nối */
    case CQ_CHAT_MESSAGE: return len >= 12 && len <= 10 + LB_USER_MAX + 1 + GE_CHAT_MAX_BYTES + 1;
    case CQ_STATE_RESYNC_REQUEST: return len == 0;
    default:            return false;
    }
}

CqErrorCode cq_error_for_parse(CqParse p) {
    switch (p) {
    case CQ_PARSE_BAD_VERSION: return CQ_E_UNSUPPORTED_VERSION;
    case CQ_PARSE_BAD_TYPE:    return CQ_E_BAD_TYPE;
    case CQ_PARSE_TOO_LARGE:   return CQ_E_TOO_LARGE;
    default:                   return CQ_E_BAD_FRAME;
    }
}

const char *cq_type_name(uint8_t type) {
    static const char *const names[] = { "?", "HELLO", "WELCOME", "PING", "PONG", "ECHO", "ERROR", "DISCONNECT",
        "RESERVED_8", "GUEST_JOIN", "GUEST_LEAVE", "GUEST_JOINED", "OK", "LIST_ROOMS", "ROOM_LIST", "CREATE_ROOM", "JOIN_ROOM",
        "LEAVE_ROOM", "ROOM_STATE", "JOIN_TEAM", "LEAVE_TEAM", "READY", "NOT_READY", "START_MATCH",
        "MATCH_STARTED", "MATCH_BOOTSTRAP", "SERVER_EVENT", "GAME_SNAPSHOT", "MOVE_REQUEST", "MOVE_RESULT",
        "PLAYER_MOVED", "INTERACT_REQUEST", "QUIZ_DATA", "QUIZ_ANSWER", "QUIZ_RESULT", "MINING_RIGHT_UPDATED",
        "RESOURCE_UPDATED", "MATCH_TIME_SYNC", "MATCH_FINISHED", "ITEM_CATALOG", "SHOP_BUY_REQUEST", "SHOP_BUY_RESULT",
        "INVENTORY_STATE", "DEFENSE_BUILD_REQUEST", "DEFENSE_BUILD_RESULT", "DEFENSE_REMOVE_REQUEST", "ATTACK_REQUEST", "ATTACK_RESULT",
        "CASTLE_STATE_UPDATED", "CHAT_SEND", "CHAT_MESSAGE", "STATE_RESYNC_REQUEST" };
    return type <= CQ_TYPE_MAX ? names[type] : "?";
}

size_t cq_encode_frame(uint8_t *out, size_t cap, uint8_t type, uint32_t request_id, const uint8_t *payload, size_t plen) {
    if (plen > CQ_MAX_PAYLOAD || cap < CQ_HDR_LEN + plen) return 0;
    cq_header_encode(out, type, request_id, (uint32_t)plen);
    if (plen) memcpy(out + CQ_HDR_LEN, payload, plen);
    return CQ_HDR_LEN + plen;
}

void cq_welcome_pack(uint8_t out[CQ_WELCOME_LEN], uint32_t session, uint32_t match_id, uint32_t worker_pid) {
    cq_put_u32(out, session); cq_put_u32(out + 4, match_id); cq_put_u32(out + 8, worker_pid);
}
void cq_welcome_unpack(const uint8_t *p, uint32_t *session, uint32_t *match_id, uint32_t *worker_pid) {
    *session = cq_get_u32(p); *match_id = cq_get_u32(p + 4); *worker_pid = cq_get_u32(p + 8);
}

size_t cq_error_pack(uint8_t *out, size_t cap, uint16_t code, const char *text) {
    size_t n = text ? strlen(text) : 0;
    if (n > CQ_ERROR_TEXT_MAX) n = CQ_ERROR_TEXT_MAX;
    if (cap < 2 + n) return 0;
    cq_put_u16(out, code);
    if (n) memcpy(out + 2, text, n);
    return 2 + n;
}
