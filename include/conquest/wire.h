#ifndef CONQUEST_WIRE_H
#define CONQUEST_WIRE_H
/* Bộ ghi/đọc có giới hạn dùng chung cho mọi payload (lobby_proto.c, game_proto.c). Số nguyên big-endian; "str" = u8 độ dài + byte. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "conquest/protocol.h"

typedef struct { uint8_t *p; size_t cap, n; bool ok; } W;
typedef struct { const uint8_t *p; size_t n, i; bool ok; } R;

static inline void w_u8(W *w, uint8_t v) { if (w->n + 1 > w->cap) { w->ok = false; return; } w->p[w->n++] = v; }
static inline void w_u16(W *w, uint16_t v) { if (w->n + 2 > w->cap) { w->ok = false; return; } cq_put_u16(w->p + w->n, v); w->n += 2; }
static inline void w_u32(W *w, uint32_t v) { if (w->n + 4 > w->cap) { w->ok = false; return; } cq_put_u32(w->p + w->n, v); w->n += 4; }
static inline void w_str(W *w, const char *s, size_t max) {
    size_t l = strlen(s);
    if (l > max || l > 255 || w->n + 1 + l > w->cap) { w->ok = false; return; }
    w->p[w->n++] = (uint8_t)l;
    memcpy(w->p + w->n, s, l);
    w->n += l;
}
static inline size_t w_done(const W *w) { return w->ok ? w->n : 0; }

static inline uint8_t r_u8(R *r) { if (r->i + 1 > r->n) { r->ok = false; return 0; } return r->p[r->i++]; }
static inline uint16_t r_u16(R *r) { if (r->i + 2 > r->n) { r->ok = false; return 0; } uint16_t v = cq_get_u16(r->p + r->i); r->i += 2; return v; }
static inline uint32_t r_u32(R *r) { if (r->i + 4 > r->n) { r->ok = false; return 0; } uint32_t v = cq_get_u32(r->p + r->i); r->i += 4; return v; }
/* Copies a str into dst (cap bytes incl. NUL). Too long or truncated input marks the reader as failed. */
static inline size_t r_str(R *r, char *dst, size_t cap) {
    uint8_t l = r_u8(r);
    if (!r->ok || r->i + l > r->n || (size_t)l + 1 > cap) { r->ok = false; if (cap) dst[0] = 0; return 0; }
    memcpy(dst, r->p + r->i, l);
    dst[l] = 0;
    r->i += l;
    return l;
}
static inline bool r_end(const R *r) { return r->ok && r->i == r->n; }
#endif
