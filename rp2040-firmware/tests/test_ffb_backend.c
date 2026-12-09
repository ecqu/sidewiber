#include "device_profile.h"
#include "ffb_backend.h"
#include "ffb_transport.h"
#include "usb_report_ids.h"

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_MSGS 64u
#define TEST_MSG_BYTES 64u

typedef struct {
    uint8_t data[TEST_MSG_BYTES];
    size_t length;
} test_message_t;

static test_message_t messages[TEST_MSGS];
static size_t message_count;
static uint32_t dropped_count;

bool ffb_transport_enqueue(const uint8_t *data, size_t length)
{
    if (!data || length == 0u || length > TEST_MSG_BYTES || message_count >= TEST_MSGS) {
        dropped_count++;
        return false;
    }
    memcpy(messages[message_count].data, data, length);
    messages[message_count].length = length;
    message_count++;
    return true;
}

uint16_t ffb_transport_occupancy(void) { return 0u; }
uint32_t ffb_transport_dropped(void) { return dropped_count; }
void ffb_transport_init(void) { message_count = 0u; dropped_count = 0u; }
void ffb_transport_task(void) {}
static unsigned discard_calls;
void ffb_transport_discard_pending(void) { ++discard_calls; }
bool ffb_transport_enqueue_coalesced(const uint8_t *data, size_t length, uint32_t key)
{
    (void)key;
    return ffb_transport_enqueue(data, length);
}
static uint32_t mock_now_ms;
uint32_t ffb_transport_now_ms(void) { return mock_now_ms; }

int main(void)
{
    uint8_t feature[4] = {0};
    const uint8_t create_sine[] = {4u}; /* HID PID effect type index 4 = Sine */
    const uint8_t device_gain[] = {254u};
    size_t before_unsupported;

    device_profile_init();
    ffb_transport_init();
    ffb_backend_init();
    assert(ffb_backend_active_profile() == DEVICE_PROFILE_UNKNOWN);
    assert(ffb_backend_select(DEVICE_PROFILE_SIDEWINDER_FFP));
    assert(ffb_backend_active_profile() == DEVICE_PROFILE_SIDEWINDER_FFP);
    ffb_backend_device_ready();
    assert(message_count == 0u); /* Wheel startup hook is a no-op in FFP mode. */

    ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                            create_sine, sizeof create_sine);
    assert(message_count == 1u);
    assert(messages[0].data[0] == 0xf0u);
    assert(messages[0].data[5] == 0x23u); /* define effect, don't autoplay */
    assert(messages[0].data[6] == 0x02u); /* SideWinder FFP sine code */
    assert(messages[0].data[messages[0].length - 1u] == 0xf7u);

    assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD,
                                   feature, sizeof feature) == 4u);
    assert(feature[0] == 2u);  /* first available SideWinder block */
    assert(feature[1] == 1u);  /* success */
    assert(feature[2] == 38u); /* 39 total, one assigned */

    assert(ffb_backend_get_feature(REPORT_ID_FEATURE_POOL_REPORT,
                                   feature, sizeof feature) == 4u);
    assert(feature[0] == 39u && feature[2] == 10u);
    assert(ffb_backend_get_feature(REPORT_ID_FEATURE_POOL_REPORT,
                                   feature, 3u) == 0u);

    ffb_backend_handle_output(REPORT_ID_OUTPUT_DEVICE_GAIN,
                              device_gain, sizeof device_gain);
    assert(message_count == 2u);
    assert(messages[1].length == 6u);
    assert(messages[1].data[0] == 0xb5u);
    assert(messages[1].data[1] == 0x7cu);
    assert(messages[1].data[2] == 0x7fu);
    assert(messages[1].data[3] == 0xa5u);
    assert(messages[1].data[4] == 0x7fu);

    ffb_backend_set_autocenter(false);
    assert(message_count == 3u);
    assert(messages[2].length == 2u);
    assert(messages[2].data[0] == 0xc5u && messages[2].data[1] == 0x06u);

    before_unsupported = message_count;
    assert(ffb_backend_select(DEVICE_PROFILE_PRECISION_PRO));
    assert(ffb_backend_active_profile() == DEVICE_PROFILE_PRECISION_PRO);
    assert(device_profile_get() == DEVICE_PROFILE_PRECISION_PRO);
    ffb_backend_handle_output(REPORT_ID_OUTPUT_DEVICE_GAIN,
                              device_gain, sizeof device_gain);
    ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                            create_sine, sizeof create_sine);
    ffb_backend_set_autocenter(true);
    ffb_backend_device_ready();
    assert(message_count == before_unsupported); /* input-only PP has no FFB */
    assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD,
                                   feature, sizeof feature) == 0u);

    assert(ffb_backend_select(DEVICE_PROFILE_GAMEPAD));
    assert(ffb_backend_active_profile() == DEVICE_PROFILE_GAMEPAD);
    assert(device_profile_get() == DEVICE_PROFILE_GAMEPAD);
    ffb_backend_handle_output(REPORT_ID_OUTPUT_DEVICE_GAIN,
                              device_gain, sizeof device_gain);
    ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                            create_sine, sizeof create_sine);
    ffb_backend_device_ready();
    assert(message_count == before_unsupported); /* GamePad also input-only */

    /* Host-gone safety: input-only profiles never emit anything. */
    {
        size_t quiet = message_count;
        ffb_backend_host_suspended();
        ffb_backend_host_detached();
        assert(message_count == quiet && discard_calls == 0u);
    }

    /* FFB Pro: suspend stops playing effects but keeps device state. */
    assert(ffb_backend_select(DEVICE_PROFILE_SIDEWINDER_FFP));
    message_count = 0u;
    ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                            create_sine, sizeof create_sine);
    assert(message_count == 1u);
    ffb_backend_host_suspended();
    assert(discard_calls == 0u);              /* nothing thrown away */
    assert(message_count == 2u);
    assert(messages[1].length == 2u && messages[1].data[0] == 0xc5u &&
           messages[1].data[1] == 0x06u);     /* C5 06 = Stop All */

    /* FFB Pro: detach discards queued traffic and resets the device, and the
     * effect allocator is back in sync with the freshly reset device. */
    ffb_backend_host_detached();
    assert(discard_calls == 1u);
    assert(message_count == 4u);
    assert(messages[2].data[0] == 0xc5u && messages[2].data[1] == 0x01u); /* Reset */
    assert(messages[3].data[0] == 0xc5u && messages[3].data[1] == 0x06u); /* Stop all/auto-centre off */
    assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD,
                                   feature, sizeof feature) == 4u);
    assert(feature[2] == 39u);                /* all 39 effect slots free again */

    puts("ffb-backend tests: PASS (real FFP engine + MIDI; PP/GamePad fail-safe input-only; host suspend/detach safety)");
    return 0;
}
