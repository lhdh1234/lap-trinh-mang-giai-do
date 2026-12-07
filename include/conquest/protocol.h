#ifndef CONQUEST_PROTOCOL_H
#define CONQUEST_PROTOCOL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "conquest/net_config.h"

/* Frame = 12-byte header + payload. All integers are big-endian (see docs/PROTOCOL.md).
 *   0  u16 magic (0x4351)   2 u8 version   3 u8 type   4 u32 request_id   8 u32 payload_length */
typedef enum { CQ_HELLO = 1, CQ_WELCOME, CQ_PING, CQ_PONG, CQ_ECHO, CQ_ERROR, CQ_DISCONNECT, CQ_TYPE_MAX = CQ_DISCONNECT } CqType;

typedef enum {
    CQ_E_BAD_FRAME = 1, CQ_E_UNSUPPORTED_VERSION, CQ_E_BAD_TYPE, CQ_E_TOO_LARGE, CQ_E_BAD_PAYLOAD,
    CQ_E_BAD_STATE, CQ_E_TIMEOUT, CQ_E_SERVER_FULL, CQ_E_SLOW_CLIENT, CQ_E_SHUTDOWN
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
