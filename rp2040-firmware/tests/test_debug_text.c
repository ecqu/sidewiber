#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "debug_text.h"

int main(void)
{
    uint8_t out[16];

    /* hex parser: spaces, commas, 0x prefixes, packed digits, case. */
    assert(dbg_parse_hex("f1 0e 43", out, sizeof out) == 3 && out[0] == 0xf1 && out[1] == 0x0e && out[2] == 0x43);
    assert(dbg_parse_hex("0xF1,0x0E", out, sizeof out) == 2 && out[0] == 0xf1 && out[1] == 0x0e);
    assert(dbg_parse_hex("f10e43", out, sizeof out) == 3 && out[2] == 0x43);
    assert(dbg_parse_hex("  f3   6A ", out, sizeof out) == 2 && out[1] == 0x6a);
    assert(dbg_parse_hex("", out, sizeof out) == 0);
    assert(dbg_parse_hex("f", out, sizeof out) == -1);        /* odd digit count */
    assert(dbg_parse_hex("f1 zz", out, sizeof out) == -1);    /* not hex */
    assert(dbg_parse_hex("11 22 33", out, 2) == -1);          /* overflow */

    /* ring: whole-line semantics, wrap-around, drop counting. */
    {
        uint8_t store[32];
        dbg_ring_t r;
        uint8_t chunk[64];
        dbg_ring_init(&r, store, sizeof store);
        assert(dbg_ring_put(&r, "0123456789", 10));
        assert(dbg_ring_put(&r, "abcdefghij", 10));
        assert(dbg_ring_used(&r) == 20);
        assert(!dbg_ring_put(&r, "0123456789ab", 12));         /* needs 12, only 11 free */
        assert(r.dropped == 1 && dbg_ring_used(&r) == 20);     /* nothing partial stored */
        assert(dbg_ring_put(&r, "xyz", 3));
        uint16_t n = dbg_ring_peek(&r, chunk, 8);
        assert(n == 8 && memcmp(chunk, "01234567", 8) == 0);
        dbg_ring_consume(&r, 8);
        assert(dbg_ring_put(&r, "WRAPWRAPWRAP", 12));          /* forces wrap */
        n = dbg_ring_peek(&r, chunk, sizeof chunk);
        assert(n == 27);
        assert(memcmp(chunk, "89abcdefghijxyzWRAPWRAPWRAP", 27) == 0);
        dbg_ring_clear(&r);
        assert(dbg_ring_used(&r) == 0);
    }
    puts("debug text tests: PASS (hex parser, whole-line ring with wrap and drop accounting)");
    return 0;
}
