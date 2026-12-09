/* Built with -DSIDEWIBER_WHEEL_EXPERIMENTAL_ENVELOPE=1 (off by default). */
#include "device_profile.h"
#include "ffb_backend.h"
#include "ffb_transport.h"
#include "usb_report_ids.h"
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

int main(void)
{
    uint8_t feat[4];
    const uint8_t sine = 3u;
    assert(ffb_backend_select(DEVICE_PROFILE_SIDEWINDER_WHEEL));
    ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT, &sine, 1u);
    assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD, feat, 4u) == 4u);
    const uint8_t id = feat[0];
    mc = 0u;
    const uint8_t se[14] = {id, 3u, 0xffu, 0xffu, 0, 0, 0, 0, 0xffu, 0xffu, 0, 0, 0, 0};
    ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_EFFECT, se, 14u);
    /* F0 wave definition: body starts after the 5-byte header; fade time is
     * body[13..14]. */
    assert(mc == 1u && msg[0][0] == 0xf0u);
    assert(msg[0][5 + 13] == 0u && msg[0][5 + 14] == 0u);   /* fade time 0 */
    assert(msg[0][5 + 12] == 0x7fu && msg[0][5 + 15] == 0x7fu); /* levels untouched */

    mc = 0u;
    const uint8_t env[7] = {id, 0xffu, 0x80u, 10u, 0u, 0xe8u, 0x03u};
    ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_ENVELOPE, env, 7u);
    assert(mc == 4u);
    for (unsigned i = 0u; i < 4u; ++i) assert(msg[i][0] == 0xf1u && msg[i][3] == id);
    assert((msg[0][2] & 0x3fu) == 0x05u && msg[0][4] == 0x7fu);            /* attack level */
    assert((msg[1][2] & 0x3fu) == 0x09u && msg[1][4] == 0x40u);            /* fade level  */
    assert((msg[2][2] & 0x3fu) == 0x06u && msg[2][4] == 5u && msg[2][5] == 0u);       /* attack 10 ms */
    assert((msg[3][2] & 0x3fu) == 0x08u && msg[3][4] == 0x74u && msg[3][5] == 3u);    /* fade 1000 ms */

    /* After the host chose an envelope, amplitude changes must not overwrite
     * the fade level it set. */
    mc = 0u;
    {
        const uint8_t per[6] = {id, 200u, 0u, 0u, 0xf4u, 0x01u};
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_PERIODIC, per, 6u);
    }
    assert(mc == 1u && msg[0][0] == 0xf1u && (msg[0][2] & 0x3fu) == 0x07u);   /* amplitude only */

    /* Unknown effect ids are ignored. */
    mc = 0u;
    const uint8_t bad[7] = {30u, 0xffu, 0u, 0, 0, 0, 0};
    ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_ENVELOPE, bad, 7u);
    assert(mc == 0u);
    puts("wheel experimental-envelope tests: PASS (neutral fade template, Set Envelope translation)");
    return 0;
}
