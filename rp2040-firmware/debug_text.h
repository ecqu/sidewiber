#ifndef SIDEWIBER_DEBUG_TEXT_H
#define SIDEWIBER_DEBUG_TEXT_H
/* Hardware-independent helpers for the optional debug serial port: a byte ring
 * that drops whole log lines (never part of one) when full, and a tolerant hex
 * parser for the `tx` command. Host-tested. */
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *buf;
    uint16_t size;      /* power of two */
    uint16_t head;      /* write index */
    uint16_t tail;      /* read index */
    uint32_t dropped;   /* whole messages discarded because the ring was full */
} dbg_ring_t;

static inline void dbg_ring_init(dbg_ring_t *r, uint8_t *storage, uint16_t size)
{
    r->buf = storage; r->size = size; r->head = r->tail = 0u; r->dropped = 0u;
}
static inline uint16_t dbg_ring_used(const dbg_ring_t *r)
{
    return (uint16_t)((r->head - r->tail) & (r->size - 1u));
}
static inline void dbg_ring_clear(dbg_ring_t *r) { r->head = r->tail = 0u; }

/* Append a whole message or none of it. Returns 1 if stored. */
static inline int dbg_ring_put(dbg_ring_t *r, const char *s, size_t n)
{
    uint16_t free_bytes = (uint16_t)(r->size - 1u - dbg_ring_used(r));
    if (n > free_bytes) { r->dropped++; return 0; }
    for (size_t i = 0u; i < n; ++i) {
        r->buf[r->head] = (uint8_t)s[i];
        r->head = (uint16_t)((r->head + 1u) & (r->size - 1u));
    }
    return 1;
}
static inline uint16_t dbg_ring_peek(const dbg_ring_t *r, uint8_t *out, uint16_t max)
{
    uint16_t n = dbg_ring_used(r);
    uint16_t t = r->tail;
    if (n > max) n = max;
    for (uint16_t i = 0u; i < n; ++i) { out[i] = r->buf[t]; t = (uint16_t)((t + 1u) & (r->size - 1u)); }
    return n;
}
static inline void dbg_ring_consume(dbg_ring_t *r, uint16_t n)
{
    r->tail = (uint16_t)((r->tail + n) & (r->size - 1u));
}

static inline int dbg_hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Parse "f1 0e 43", "0xF1,0x0E", "f10e43" ... into bytes. Returns the count,
 * or -1 on a bad character, an odd number of digits in a token, or overflow. */
static inline int dbg_parse_hex(const char *s, uint8_t *out, size_t max)
{
    size_t n = 0u;
    while (*s) {
        while (*s == ' ' || *s == ',' || *s == '\t') ++s;
        if (!*s) break;
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
        int digits = 0, acc = 0;
        while (*s && *s != ' ' && *s != ',' && *s != '\t') {
            int v = dbg_hexval(*s++);
            if (v < 0) return -1;
            acc = (acc << 4) | v;
            if (++digits == 2) {
                if (n >= max) return -1;
                out[n++] = (uint8_t)acc; acc = 0; digits = 0;
            }
        }
        if (digits != 0) return -1;
    }
    return (int)n;
}

#endif
