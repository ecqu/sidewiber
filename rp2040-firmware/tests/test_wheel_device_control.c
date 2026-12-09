/* Wheel: emulated Enable/Disable Actuators and Pause/Continue, finite-effect
 * aging, and honouring gain 0 on condition effects (how Linux hid-pidff turns
 * autocenter off). Uses only F2 Start/Stop and F3 Stop All, the verified
 * primitives. */
#include "device_profile.h"
#include "ffb_backend.h"
#include "ffb_transport.h"
#include "usb_report_ids.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MAXM 256u
static uint8_t msg[MAXM][64];
static size_t msg_len[MAXM];
static size_t mc;
static uint32_t now_ms;

bool ffb_transport_enqueue(const uint8_t *d, size_t n)
{
    assert(mc < MAXM && n <= 64u);
    memcpy(msg[mc], d, n);
    msg_len[mc++] = n;
    return true;
}
bool ffb_transport_enqueue_coalesced(const uint8_t *d, size_t n, uint32_t key)
{
    (void)key;
    return ffb_transport_enqueue(d, n);
}
uint16_t ffb_transport_occupancy(void) { return 0u; }
uint32_t ffb_transport_dropped(void) { return 0u; }
void ffb_transport_init(void) { mc = 0u; }
void ffb_transport_task(void) {}
void ffb_transport_discard_pending(void) {}
uint32_t ffb_transport_now_ms(void) { return now_ms; }

static uint8_t start_nibble, stop_nibble;

static bool is_f2(size_t i, uint8_t nibble, uint8_t id)
{
    return msg_len[i] == 3u && msg[i][0] == 0xf2u && (msg[i][1] >> 4) == nibble &&
           msg[i][2] == id;
}
static bool is_f3(size_t i) { return msg[i][0] == 0xf3u; }

static void out(uint8_t report, const uint8_t *d, uint16_t n)
{
    ffb_backend_handle_output(report, d, n);
}
static void op(uint8_t id, uint8_t operation)
{
    const uint8_t b[3] = {id, operation, 1u};
    out(REPORT_ID_OUTPUT_EFFECT_OPERATION, b, 3u);
}
static void control(uint8_t c) { out(REPORT_ID_OUTPUT_DEVICE_CONTROL, &c, 1u); }

static uint8_t create(uint8_t usb_type, uint8_t gain, uint16_t duration)
{
    uint8_t feat[4];
    uint8_t type = usb_type;
    ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT, &type, 1u);
    assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD, feat, 4u) == 4u);
    uint8_t id = feat[0];
    uint8_t se[14] = {id, usb_type, (uint8_t)duration, (uint8_t)(duration >> 8),
                      0, 0, 0, 0, gain, 0xffu, 0, 0, 0, 0};
    out(REPORT_ID_OUTPUT_SET_EFFECT, se, 14u);
    return id;
}

static void fresh(void)
{
    assert(ffb_backend_select(DEVICE_PROFILE_SIDEWINDER_WHEEL));
    mc = 0u;
    now_ms = 0u;
}

int main(void)
{
    /* Learn the wire form of Start and Stop from the verified normal path. */
    fresh();
    uint8_t a = create(3u, 0xffu, 0xffffu);
    uint8_t b = create(3u, 0xffu, 0xffffu);
    assert(a == 2u && b == 3u);
    mc = 0u;
    op(a, 1u); op(a, 3u);
    assert(mc == 2u && msg[0][0] == 0xf2u && msg[1][0] == 0xf2u);
    start_nibble = msg[0][1] >> 4;
    stop_nibble = msg[1][1] >> 4;
    assert(start_nibble != stop_nibble);

    /* Disable: silence once; starts are remembered, not sent; Enable replays. */
    fresh(); a = create(3u, 0xffu, 0xffffu); b = create(3u, 0xffu, 0xffffu);
    op(a, 1u); op(b, 1u);
    mc = 0u;
    control(2u);
    assert(mc == 1u && is_f3(0));
    control(2u);                                  /* idempotent */
    assert(mc == 1u);
    op(a, 1u);                                    /* start while disabled */
    assert(mc == 1u);
    control(1u);
    assert(mc == 3u && is_f2(1, start_nibble, a) && is_f2(2, start_nibble, b));
    control(1u);                                  /* idempotent */
    assert(mc == 3u);

    /* Pause / Continue, and Continue stays silent while still disabled. */
    mc = 0u;
    control(5u);
    assert(mc == 1u && is_f3(0));
    control(2u);                                  /* disable while paused */
    mc = 0u;
    control(6u);                                  /* continue, still disabled */
    assert(mc == 0u);
    control(1u);                                  /* enable -> now both resume */
    assert(mc == 2u && is_f2(0, start_nibble, a) && is_f2(1, start_nibble, b));

    /* An effect the host stopped is not resurrected by Continue. */
    control(5u);
    op(a, 3u);
    mc = 0u;
    control(6u);
    assert(mc == 1u && is_f2(0, start_nibble, b));

    /* Stop All forgets everything. */
    control(3u);
    control(5u);
    mc = 0u;
    control(6u);
    assert(mc == 0u);

    /* Finite effects that already ended are not replayed on resume. */
    fresh(); a = create(3u, 0xffu, 1000u); b = create(3u, 0xffu, 0xffffu);
    op(a, 1u); op(b, 1u);
    control(5u);
    now_ms = 5000u;
    mc = 0u;
    control(6u);
    assert(mc == 1u && is_f2(0, start_nibble, b));
    /* ... but a finite effect still within its duration is. */
    fresh(); a = create(3u, 0xffu, 4000u);
    op(a, 1u);
    control(5u);
    now_ms = 1000u;
    mc = 0u;
    control(6u);
    assert(mc == 1u && is_f2(0, start_nibble, a));

    /* Reset re-enables output. */
    fresh(); a = create(3u, 0xffu, 0xffffu);
    control(2u);
    control(4u);
    a = create(3u, 0xffu, 0xffffu);
    mc = 0u;
    op(a, 1u);
    assert(mc == 1u && is_f2(0, start_nibble, a));

    /* Solo start stops everything else and forgets the others. */
    fresh(); a = create(3u, 0xffu, 0xffffu); b = create(3u, 0xffu, 0xffffu);
    op(a, 1u);
    op(b, 2u);
    control(5u);
    mc = 0u;
    control(6u);
    assert(mc == 1u && is_f2(0, start_nibble, b));

    /* Condition effect with gain 0 produces no force (Linux autocenter off). */
    fresh();
    uint8_t spring = create(7u, 0u, 0xffffu);
    const uint8_t cond[8] = {spring, 0, 0, 100u, 100u, 0xffu, 0xffu, 0u};
    out(REPORT_ID_OUTPUT_SET_CONDITION, cond, 8u);
    mc = 0u;
    op(spring, 1u);
    assert(mc == 0u);                              /* muted: nothing started */
    {   /* raising the gain starts it */
        uint8_t se[14] = {spring, 7u, 0xffu, 0xffu, 0, 0, 0, 0, 0xffu, 0xffu, 0, 0, 0, 0};
        out(REPORT_ID_OUTPUT_SET_EFFECT, se, 14u);
        assert(mc == 1u && is_f2(0, start_nibble, spring));
        se[8] = 0u;                                /* ... and zeroing it stops it */
        out(REPORT_ID_OUTPUT_SET_EFFECT, se, 14u);
        assert(mc == 2u && is_f2(1, stop_nibble, spring));
        se[8] = 0u;                                /* unchanged gain: no traffic */
        out(REPORT_ID_OUTPUT_SET_EFFECT, se, 14u);
        assert(mc == 2u);
    }
    /* Gain 0 on a condition also survives a Pause/Continue cycle. */
    control(5u);
    mc = 0u;
    control(6u);
    assert(mc == 0u);

    /* Non-condition effects are unaffected by the gain rule. */
    fresh(); a = create(3u, 0u, 0xffffu);
    mc = 0u;
    op(a, 1u);
    assert(mc == 1u && is_f2(0, start_nibble, a));

    /* Durations above 32766 ms must clamp, not wrap (60000 ms used to become
     * 27232 ms). Packed bytes: body[3], body[4] = F0 bytes 8 and 9. */
    fresh();
    mc = 0u;
    (void)create(3u, 0xffu, 60000u);
    {
        size_t f0 = mc;
        for (size_t i = 0u; i < mc; ++i)
            if (msg[i][0] == 0xf0u) f0 = i;
        assert(f0 < mc && msg_len[f0] >= 10u);
        assert(msg[f0][8] == 0x7fu && msg[f0][9] == 0x7fu);   /* 32766 ms, not 27232 */
    }
    mc = 0u;
    (void)create(3u, 0xffu, 0xffffu);                      /* infinite stays 0 */
    {
        size_t f0 = mc;
        for (size_t i = 0u; i < mc; ++i)
            if (msg[i][0] == 0xf0u) f0 = i;
        assert(f0 < mc && msg[f0][8] == 0u && msg[f0][9] == 0u);
    }

    /* Periodic waves: the F0 definition carries a flat envelope. The fade
     * level (body[15]) must equal the amplitude (body[12]); the 0x7f default
     * made every periodic effect ramp up toward full scale. */
    fresh();
    {
        uint8_t feat[4];
        const uint8_t sine = 3u;
        ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT, &sine, 1u);
        assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD, feat, 4u) == 4u);
        const uint8_t id = feat[0];
        const uint8_t per[6] = {id, 100u, 0u, 0u, 0xf4u, 0x01u};
        out(REPORT_ID_OUTPUT_SET_PERIODIC, per, 6u);          /* before Set Effect */
        mc = 0u;
        uint8_t se[14] = {id, 3u, 0xffu, 0xffu, 0, 0, 0, 0, 0xffu, 0, 0, 0, 0, 0};
        out(REPORT_ID_OUTPUT_SET_EFFECT, se, 14u);
        size_t f0 = mc;
        for (size_t i = 0u; i < mc; ++i) if (msg[i][0] == 0xf0u) f0 = i;
        assert(f0 < mc);
        assert(msg[f0][5 + 12] != 0x7fu);                     /* real amplitude */
        assert(msg[f0][5 + 15] == msg[f0][5 + 12]);           /* flat envelope  */
    }

    puts("wheel device-control tests: PASS (enable/disable/pause/continue emulation, finite aging, condition gain 0)");
    return 0;
}
