/* Built with -DSIDEWIBER_DEBUG_SERIAL=1: the wf1 debug write must produce the
 * same well-formed F1 messages as the normal encoder. */
#include "device_profile.h"
#include "ffb_backend.h"
#include "ffb_transport.h"
#include "ffb_wheel_backend.h"
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t msg[64][64];
static size_t msg_len[64];
static size_t mc;
bool ffb_transport_enqueue(const uint8_t *d, size_t n)
{ assert(mc < 64u && n <= 64u); memcpy(msg[mc], d, n); msg_len[mc++] = n; return true; }
bool ffb_transport_enqueue_coalesced(const uint8_t *d, size_t n, uint32_t k)
{ (void)k; return ffb_transport_enqueue(d, n); }
uint16_t ffb_transport_occupancy(void) { return 0u; }
uint32_t ffb_transport_dropped(void) { return 0u; }
void ffb_transport_init(void) { mc = 0u; }
void ffb_transport_task(void) {}
void ffb_transport_discard_pending(void) {}
uint32_t ffb_transport_now_ms(void) { return 0u; }

static bool checksum_ok(const uint8_t *m)
{
    unsigned sum = m[0] + (m[2] & 0x3fu) + m[3] + m[4] + m[5];
    return m[1] == (uint8_t)((0x80u - sum) & 0x7fu);
}

int main(void)
{
    assert(ffb_backend_select(DEVICE_PROFILE_SIDEWINDER_WHEEL));
    for (unsigned id = 1u; id <= 40u; id += 13u) {
        for (unsigned addr = 0u; addr < 64u; addr += 7u) {
            for (unsigned v = 0u; v <= 0x3fffu; v += 997u) {
                mc = 0u;
                assert(ffb_wheel_backend_debug_f1((uint8_t)id, (uint8_t)addr, (uint16_t)v));
                size_t f1 = mc;
                for (size_t i = 0u; i < mc; ++i) if (msg[i][0] == 0xf1u) f1 = i;
                assert(f1 < mc && msg_len[f1] == 6u);
                const uint8_t *m = msg[f1];
                assert((m[2] & 0x3fu) == addr && m[3] == id);
                assert((unsigned)(m[4] | (m[5] << 7)) == v);        /* plain 14-bit split */
                assert(m[4] < 0x80u && m[5] < 0x80u && m[1] < 0x80u);
                assert(checksum_ok(m));
            }
        }
    }
    puts("wheel debug wf1 tests: PASS (valid checksum, 7-bit data bytes, 14-bit split)");
    return 0;
}
