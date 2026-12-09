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
#define TEST_MSG_BYTES 128u

typedef struct {
    uint8_t data[TEST_MSG_BYTES];
    size_t length;
} test_message_t;

static test_message_t messages[TEST_MSGS];
static size_t message_count;

bool ffb_transport_enqueue(const uint8_t *data, size_t length)
{
    if (!data || length == 0u || length > TEST_MSG_BYTES || message_count >= TEST_MSGS)
        return false;
    memcpy(messages[message_count].data, data, length);
    messages[message_count].length = length;
    ++message_count;
    return true;
}

uint16_t ffb_transport_occupancy(void) { return 0u; }
uint32_t ffb_transport_dropped(void) { return 0u; }
void ffb_transport_init(void) { message_count = 0u; }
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

/* The periodic amplitude change is followed by an F1 write of the envelope
 * fade level (address 9) with the same value, so the force does not ramp. */
static void expect_fade_level(size_t index, uint8_t amplitude)
{
    const uint8_t *m = messages[index].data;
    unsigned sum;
    assert(messages[index].length == 6u);
    assert(m[0] == 0xf1u && (m[2] & 0x3fu) == 0x09u && m[3] == 0x02u);
    assert(m[4] == amplitude && m[5] == 0u);
    sum = m[0] + (m[2] & 0x3fu) + m[3] + m[4] + m[5];
    assert(m[1] == (uint8_t)((0x80u - sum) & 0x7fu));
}

static void expect_packet(size_t index, const uint8_t *expected, size_t length)
{
    assert(index < message_count);
    assert(messages[index].length == length);
    assert(memcmp(messages[index].data, expected, length) == 0);
}

static const uint8_t expected_startup[] = {
        0xf3u, 0x1du,
        0xf1u, 0x0eu, 0x43u, 0x01u, 0x00u, 0x7du,
        0xf1u, 0x7eu, 0x04u, 0x01u, 0x3eu, 0x4eu,
        0xf1u, 0x1cu, 0x45u, 0x01u, 0x3eu, 0x2fu,
        0xf1u, 0x0bu, 0x46u, 0x01u, 0x7du, 0x00u,
        0xf3u, 0x1du
    };

static void test_startup_stream(void)
{
    expect_packet(0u, expected_startup, sizeof(expected_startup));
}

int main(void)
{
    uint8_t feature[4] = {0};
    const uint8_t create_sine[] = {3u}; /* Wheel usage order: Constant, Square, Sine, ... */
    const uint8_t set_effect[] = {
        2u, 3u, 0xffu, 0xffu, 0u, 0u, 0u, 0u,
        0xffu, 0u, 0u, 0u, 0u
    };
    const uint8_t envelope[] = {2u, 0xffu, 0xffu, 0u, 0u, 0u, 0u};
    const uint8_t periodic[] = {2u, 115u, 0u, 0u, 0xf4u, 0x01u};
    const uint8_t set_effect_gain_half[] = {
        2u, 3u, 0xffu, 0xffu, 0u, 0u, 0u, 0u,
        0x80u, 0u, 0u, 0u, 0u
    };
    const uint8_t device_gain[] = {0xbfu};
    const uint8_t start_effect[] = {2u, 1u, 0u};
    const uint8_t stop_all[] = {3u};
    const uint8_t free_effect[] = {2u};
    const uint8_t reset[] = {4u};
    const uint8_t unsupported_type[] = {11u}; /* Friction remains deliberately unadvertised. */
    const uint8_t create_sine_after_reset[] = {3u};
    const uint8_t set_effect_500ms[] = {
        2u, 3u, 0xf4u, 0x01u, 0u, 0u, 0u, 0u,
        0xffu, 0u, 0u, 0u, 0u
    };
    const uint8_t free_all[] = {0xffu};
    static const uint8_t expected_gain[] = {0xf1u, 0x30u, 0x40u, 0x00u, 0x5fu, 0x00u};
    static const uint8_t expected_periodic_amplitude[] = {0xf1u, 0x4du, 0x47u, 0x02u, 0x39u, 0x00u};
    static const uint8_t expected_gain_scaled_amplitude[] = {0xf1u, 0x69u, 0x47u, 0x02u, 0x1du, 0x00u};
    static const uint8_t expected_start[] = {0xf2u, 0x2du, 0x02u};
    static const uint8_t expected_stop_all[] = {0xf3u, 0x6au};
    static const uint8_t expected_free[] = {0xf2u, 0x1eu, 0x02u};
    static const uint8_t expected_free_all[] = {0xf2u, 0x14u, 0x7fu};
    static const uint8_t expected_constant_magnitude_50[] = {0xf1u, 0x55u, 0x46u, 0x02u, 0x32u, 0x00u};
    static const uint8_t expected_constant_magnitude_127[] = {0xf1u, 0x08u, 0x46u, 0x02u, 0x7fu, 0x00u};
    static const uint8_t expected_constant_direction_negative[] = {0xf1u, 0x05u, 0x49u, 0x02u, 0x7fu, 0x00u};
    static const uint8_t expected_constant_magnitude_zero[] = {0xf1u, 0x07u, 0x06u, 0x02u, 0x00u, 0x00u};
    static const uint8_t expected_constant_direction_zero[] = {0xf1u, 0x04u, 0x09u, 0x02u, 0x00u, 0x00u};
    static const uint8_t expected_constant_magnitude_half_gain[] = {0xf1u, 0x6eu, 0x46u, 0x02u, 0x19u, 0x00u};

    device_profile_init();
    ffb_transport_init();
    ffb_backend_init();
    assert(ffb_backend_select(DEVICE_PROFILE_SIDEWINDER_WHEEL));
    assert(ffb_backend_active_profile() == DEVICE_PROFILE_SIDEWINDER_WHEEL);

    /* The main firmware notifies the backend after the first valid Wheel
     * packet. That queues startup once the externally powered wheel is present. */
    ffb_backend_device_ready();
    assert(message_count == 1u);
    test_startup_stream();

    /* A subsequent host Create New Effect request must not resend startup. */
    ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                            create_sine, sizeof(create_sine));
    assert(message_count == 1u);

    assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD,
                                   feature, sizeof(feature)) == 4u);
    assert(feature[0] == 2u && feature[1] == 1u);
    assert(feature[2] == 0xffu && feature[3] == 0xffu);

    assert(ffb_backend_get_feature(REPORT_ID_FEATURE_POOL_REPORT,
                                   feature, sizeof(feature)) == 4u);
    assert(feature[0] == 0xffu && feature[1] == 0xffu);
    assert(feature[2] == 10u && feature[3] == 3u);

    ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_EFFECT,
                              set_effect, sizeof(set_effect));
    assert(message_count == 2u);
    assert(messages[1].length == 26u);
    assert(messages[1].data[0] == 0xf0u);
    assert(messages[1].data[1] == 0x00u && messages[1].data[2] == 0x01u);
    assert(messages[1].data[3] == 0x0au && messages[1].data[4] == 0x15u);
    assert(messages[1].data[5] == 0x20u); /* Wheel F0 waveform command */
    assert(messages[1].data[6] == 0x02u); /* Sine */
    assert(messages[1].data[7] == 0x7fu);
    assert(messages[1].data[8] == 0u && messages[1].data[9] == 0u); /* infinite duration */
    assert(messages[1].data[10] == 0x40u); /* F0 direction field */
    assert(messages[1].data[12] == 0x00u && messages[1].data[13] == 0x40u); /* known phase default */
    assert(messages[1].data[23] == 0x3eu); /* default Y offset */
    assert(messages[1].data[25] == 0xf7u);

    /* Linux sends Set Envelope for PID periodic upload. The Wheel backend
     * currently accepts it but keeps the full-level F0 envelope defaults. */
    ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_ENVELOPE,
                              envelope, sizeof(envelope));
    assert(message_count == 2u);

    ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_PERIODIC,
                              periodic, sizeof(periodic));
    assert(message_count == 4u);
    expect_packet(2u, expected_periodic_amplitude, sizeof(expected_periodic_amplitude));
    expect_fade_level(3u, expected_periodic_amplitude[4]);

    /* A later Set Effect gain change must rescale the cached raw magnitude. */
    ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_EFFECT,
                              set_effect_gain_half, sizeof(set_effect_gain_half));
    assert(message_count == 6u);
    expect_packet(4u, expected_gain_scaled_amplitude,
                  sizeof(expected_gain_scaled_amplitude));
    expect_fade_level(5u, expected_gain_scaled_amplitude[4]);

    ffb_backend_handle_output(REPORT_ID_OUTPUT_DEVICE_GAIN,
                              device_gain, sizeof(device_gain));
    assert(message_count == 7u);
    expect_packet(6u, expected_gain, sizeof(expected_gain));

    {
        const uint8_t periodic_750[] = {2u, 115u, 0, 0, 0xeeu, 0x02u};
        static const uint8_t expected_period_750[] = {0xf1u, 0x10u, 0x4au, 0x02u, 0x6eu, 0x05u};
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_PERIODIC,
                                  periodic_750, sizeof(periodic_750));
        assert(message_count == 8u);
        expect_packet(7u, expected_period_750, sizeof(expected_period_750));
    }

    ffb_backend_handle_output(REPORT_ID_OUTPUT_EFFECT_OPERATION,
                              start_effect, sizeof(start_effect));
    assert(message_count == 9u);
    expect_packet(8u, expected_start, sizeof(expected_start));

    ffb_backend_handle_output(REPORT_ID_OUTPUT_DEVICE_CONTROL,
                              stop_all, sizeof(stop_all));
    assert(message_count == 10u);
    expect_packet(9u, expected_stop_all, sizeof(expected_stop_all));

    ffb_backend_handle_output(REPORT_ID_OUTPUT_BLOCK_FREE,
                              free_effect, sizeof(free_effect));
    assert(message_count == 11u);
    expect_packet(10u, expected_free, sizeof(expected_free));

    ffb_backend_handle_output(REPORT_ID_OUTPUT_DEVICE_CONTROL,
                              reset, sizeof(reset));
    /* Device Reset must replay the whole startup/configuration sequence. */
    assert(message_count == 12u);
    expect_packet(11u, expected_startup, sizeof(expected_startup));

    ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                            unsupported_type, sizeof(unsupported_type));
    assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD,
                                   feature, sizeof(feature)) == 4u);
    assert(feature[0] == 0u && feature[1] == 3u);
    assert(message_count == 12u); /* unsupported types don't reach the Wheel */

    /* Finite USB duration 500 ms becomes packed MIDI bytes 0x7a, 0x01.
     * This specifically guards the AVR driver's non-contiguous packed form. */
    ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                            create_sine_after_reset, sizeof(create_sine_after_reset));
    assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD,
                                   feature, sizeof(feature)) == 4u);
    assert(feature[0] == 2u && feature[1] == 1u);
    ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_EFFECT,
                              set_effect_500ms, sizeof(set_effect_500ms));
    assert(message_count == 13u);
    assert(messages[12].length == 26u);
    assert(messages[12].data[8] == 0x7au);
    assert(messages[12].data[9] == 0x01u);

    ffb_backend_handle_output(REPORT_ID_OUTPUT_BLOCK_FREE,
                              free_all, sizeof(free_all));
    assert(message_count == 15u);
    expect_packet(13u, expected_stop_all, sizeof(expected_stop_all));
    expect_packet(14u, expected_free_all, sizeof(expected_free_all));

    /* Constant force follows the Wheel alpha1 F0 template and F1 attribute
     * mapping: magnitude at 0x06, force direction at 0x09. */
    {
        const uint8_t create_constant[] = {1u};
        const uint8_t set_effect_constant[] = {
            2u, 1u, 0xffu, 0xffu, 0u, 0u, 0u, 0u,
            0xffu, 0u, 0u, 0u, 0u
        };
        const uint8_t constant_plus_100[] = {2u, 100u, 0u};
        const uint8_t constant_minus_255[] = {2u, 1u, 0xffu};
        const uint8_t constant_zero[] = {2u, 0u, 0u};
        const uint8_t set_effect_constant_half_gain[] = {
            2u, 1u, 0xffu, 0xffu, 0u, 0u, 0u, 0u,
            0x80u, 0u, 0u, 0u, 0u
        };
        uint8_t constant_load[4] = {0};

        ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                                create_constant, sizeof(create_constant));
        assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD,
                                       constant_load, sizeof(constant_load)) == 4u);
        assert(constant_load[0] == 2u && constant_load[1] == 1u);
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_EFFECT,
                                  set_effect_constant, sizeof(set_effect_constant));
        assert(message_count == 16u);
        assert(messages[15].length == 22u);
        {
            static const uint8_t expected_constant_f0[] = {
                0xf0u, 0x00u, 0x01u, 0x0au, 0x15u,
                0x20u, 0x06u, 0x7fu, 0x00u, 0x00u, 0x00u,
                0x7fu, 0x7fu, 0x00u, 0x00u, 0x7fu,
                0x00u, 0x00u, 0x7fu, 0x00u, 0x5fu, 0xf7u
            };
            expect_packet(15u, expected_constant_f0, sizeof(expected_constant_f0));
        }

        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_CONSTANT,
                                  constant_plus_100, sizeof(constant_plus_100));
        assert(message_count == 17u);
        expect_packet(16u, expected_constant_magnitude_50,
                      sizeof(expected_constant_magnitude_50));

        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_CONSTANT,
                                  constant_minus_255, sizeof(constant_minus_255));
        assert(message_count == 19u);
        expect_packet(18u, expected_constant_direction_negative,
                      sizeof(expected_constant_direction_negative));
        /* The signed extreme remains full magnitude; only the direction
         * changes relative to the previous +100 report. */
        expect_packet(17u, expected_constant_magnitude_127,
                      sizeof(expected_constant_magnitude_127));

        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_CONSTANT,
                                  constant_zero, sizeof(constant_zero));
        assert(message_count == 21u);
        expect_packet(19u, expected_constant_magnitude_zero,
                      sizeof(expected_constant_magnitude_zero));
        expect_packet(20u, expected_constant_direction_zero,
                      sizeof(expected_constant_direction_zero));

        /* Per-effect gain is applied to signed constant magnitude, too. */
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_CONSTANT,
                                  constant_plus_100, sizeof(constant_plus_100));
        assert(message_count == 22u);
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_EFFECT,
                                  set_effect_constant_half_gain,
                                  sizeof(set_effect_constant_half_gain));
        assert(message_count == 23u);
        expect_packet(22u, expected_constant_magnitude_half_gain,
                      sizeof(expected_constant_magnitude_half_gain));
    }

    /* Spring/Damper use the alpha1 one-axis condition mapping. The Wheel
     * receives the correct 0x08/0x09 F0 condition template, then F1 updates
     * to positive/negative coefficients for parameter block offset zero. */
    {
        const uint8_t create_spring[] = {7u};
        const uint8_t set_effect_spring[] = {
            3u, 7u, 0xffu, 0xffu, 0u, 0u, 0u, 0u,
            0xffu, 0u, 0u, 0u, 0u
        };
        const uint8_t spring_condition[] = {3u, 0u, 0u, 128u, 64u, 255u, 255u, 0u};
        const uint8_t spring_condition_other_axis[] = {3u, 1u, 0u, 255u, 255u, 255u, 255u, 0u};
        const uint8_t create_damper[] = {8u};
        const uint8_t set_effect_damper[] = {
            4u, 8u, 0xffu, 0xffu, 0u, 0u, 0u, 0u,
            0xffu, 0u, 0u, 0u, 0u
        };
        const uint8_t damper_condition[] = {4u, 0u, 0u, 64u, 64u, 255u, 255u, 0u};
        uint8_t load[4] = {0};
        static const uint8_t expected_spring_f0[] = {
            0xf0u, 0x00u, 0x01u, 0x0au, 0x15u,
            0x20u, 0x08u, 0x7fu, 0x00u, 0x00u, 0x00u,
            0x00u, 0x7du, 0x3eu, 0x3fu, 0x3eu, 0x3fu,
            0x7du, 0x00u, 0x65u, 0xf7u
        };
        static const uint8_t expected_spring_positive[] = {
            0xf1u, 0x0au, 0x06u, 0x03u, 0x7du, 0x7fu
        };
        static const uint8_t expected_spring_negative[] = {
            0xf1u, 0x29u, 0x43u, 0x03u, 0x00u, 0x60u
        };
        static const uint8_t expected_damper_f0[] = {
            0xf0u, 0x00u, 0x01u, 0x0au, 0x15u,
            0x20u, 0x09u, 0x7fu, 0x00u, 0x00u, 0x00u,
            0x00u, 0x7du, 0x3eu, 0x3fu, 0x3eu, 0x3fu,
            0x7du, 0x00u, 0x64u, 0xf7u
        };
        static const uint8_t expected_damper_positive[] = {
            0xf1u, 0x69u, 0x06u, 0x04u, 0x7du, 0x1fu
        };
        static const uint8_t expected_damper_negative[] = {
            0xf1u, 0x28u, 0x43u, 0x04u, 0x00u, 0x60u
        };

        ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                                create_spring, sizeof(create_spring));
        assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD,
                                       load, sizeof(load)) == 4u);
        assert(load[0] == 3u && load[1] == 1u);
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_EFFECT,
                                  set_effect_spring, sizeof(set_effect_spring));
        assert(message_count == 24u);
        expect_packet(23u, expected_spring_f0, sizeof(expected_spring_f0));

        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_CONDITION,
                                  spring_condition, sizeof(spring_condition));
        assert(message_count == 26u);
        expect_packet(24u, expected_spring_positive, sizeof(expected_spring_positive));
        expect_packet(25u, expected_spring_negative, sizeof(expected_spring_negative));

        /* The alpha1 reference deliberately ignores the second condition
         * block; ensure it cannot overwrite the steering-axis coefficients. */
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_CONDITION,
                                  spring_condition_other_axis,
                                  sizeof(spring_condition_other_axis));
        assert(message_count == 26u);

        ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                                create_damper, sizeof(create_damper));
        assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD,
                                       load, sizeof(load)) == 4u);
        assert(load[0] == 4u && load[1] == 1u);
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_EFFECT,
                                  set_effect_damper, sizeof(set_effect_damper));
        assert(message_count == 27u);
        expect_packet(26u, expected_damper_f0, sizeof(expected_damper_f0));
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_CONDITION,
                                  damper_condition, sizeof(damper_condition));
        assert(message_count == 29u);
        expect_packet(27u, expected_damper_positive, sizeof(expected_damper_positive));
        expect_packet(28u, expected_damper_negative, sizeof(expected_damper_negative));
    }

    /* Inertia uses the same Wheel F0 four-point condition structure and
     * positive/negative coefficient updates as Spring and Damper (alpha1
     * contributor source and Wheel discussion #54). */
    {
        const uint8_t create_inertia[] = {10u};
        const uint8_t set_effect_inertia[] = {
            5u, 10u, 0xffu, 0xffu, 0u, 0u, 0u, 0u,
            0xffu, 0u, 0u, 0u, 0u
        };
        const uint8_t inertia_condition[] = {5u, 0u, 0u, 128u, 64u, 255u, 255u, 0u};
        uint8_t load[4] = {0};
        static const uint8_t expected_inertia_f0[] = {
            0xf0u, 0x00u, 0x01u, 0x0au, 0x15u,
            0x20u, 0x0au, 0x7fu, 0x00u, 0x00u, 0x00u,
            0x00u, 0x7du, 0x3eu, 0x3fu, 0x3eu, 0x3fu,
            0x7du, 0x00u, 0x63u, 0xf7u
        };
        static const uint8_t expected_inertia_positive[] = {
            0xf1u, 0x08u, 0x06u, 0x05u, 0x7du, 0x7fu
        };
        static const uint8_t expected_inertia_negative[] = {
            0xf1u, 0x27u, 0x43u, 0x05u, 0x00u, 0x60u
        };

        ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                                create_inertia, sizeof(create_inertia));
        assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD,
                                       load, sizeof(load)) == 4u);
        assert(load[0] == 5u && load[1] == 1u);
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_EFFECT,
                                  set_effect_inertia, sizeof(set_effect_inertia));
        assert(message_count == 30u);
        expect_packet(29u, expected_inertia_f0, sizeof(expected_inertia_f0));
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_CONDITION,
                                  inertia_condition, sizeof(inertia_condition));
        assert(message_count == 32u);
        expect_packet(30u, expected_inertia_positive, sizeof(expected_inertia_positive));
        expect_packet(31u, expected_inertia_negative, sizeof(expected_inertia_negative));
    }

    /* Ramp uses the Wheel's separate ramp template. Set Ramp values update
     * y1/start (F1 07), y2/end (F1 0b), midpoint (F1 0a), and direction
     * (F1 02). The direction polarity is called out for wheel verification
     * because the protocol wiki's prose and formula disagree. */
    {
        const uint8_t create_ramp[] = {9u};
        const uint8_t set_effect_ramp[] = {
            6u, 9u, 0xffu, 0xffu, 0u, 0u, 0u, 0u,
            0xffu, 0u, 0u, 0u, 0u
        };
        const uint8_t set_ramp[] = {6u, 0xc0u, 0x3fu}; /* -64 to +63 */
        uint8_t load[4] = {0};
        static const uint8_t expected_ramp_start[] = {
            0xf1u, 0x62u, 0x47u, 0x06u, 0x20u, 0x00u
        };
        static const uint8_t expected_ramp_end[] = {
            0xf1u, 0x1fu, 0x4bu, 0x06u, 0x5fu, 0x00u
        };
        static const uint8_t expected_ramp_midpoint[] = {
            0xf1u, 0x7eu, 0x4au, 0x06u, 0x01u, 0x00u
        };
        static const uint8_t expected_ramp_direction[] = {
            0xf1u, 0x07u, 0x02u, 0x06u, 0x00u, 0x00u
        };

        ffb_backend_set_feature(REPORT_ID_FEATURE_CREATE_NEW_EFFECT,
                                create_ramp, sizeof(create_ramp));
        assert(ffb_backend_get_feature(REPORT_ID_FEATURE_BLOCK_LOAD,
                                       load, sizeof(load)) == 4u);
        assert(load[0] == 6u && load[1] == 1u);
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_EFFECT,
                                  set_effect_ramp, sizeof(set_effect_ramp));
        assert(message_count == 33u);
        /* F0 is 5-byte header + 19-byte body + checksum + F7. */
        assert(messages[32].length == 26u);
        assert(messages[32].data[5] == 0x20u && messages[32].data[6] == 0x05u);
        assert(messages[32].data[10] == 0x40u); /* default increasing-direction flag */
        assert(messages[32].data[17] == 0x7fu); /* default ramp delta */
        assert(messages[32].data[23] == 0x3eu); /* default midpoint */
        ffb_backend_handle_output(REPORT_ID_OUTPUT_SET_RAMP,
                                  set_ramp, sizeof(set_ramp));
        assert(message_count == 37u);
        expect_packet(33u, expected_ramp_start, sizeof(expected_ramp_start));
        expect_packet(34u, expected_ramp_end, sizeof(expected_ramp_end));
        expect_packet(35u, expected_ramp_midpoint, sizeof(expected_ramp_midpoint));
        expect_packet(36u, expected_ramp_direction, sizeof(expected_ramp_direction));
    }

    /* Host-gone safety on the Wheel: stop all effects; detach also discards
     * queued traffic. The Wheel is already started at this point. */
    {
        size_t base = message_count;
        unsigned discards = discard_calls;
        ffb_backend_host_suspended();
        assert(message_count == base + 1u);
        assert(messages[base].length == 2u && messages[base].data[0] == 0xf3u &&
               messages[base].data[1] == 0x6au);        /* F3 6A = Stop All */
        assert(discard_calls == discards);
        ffb_backend_host_detached();
        assert(discard_calls == discards + 1u);
        assert(message_count == base + 2u);
        assert(messages[base + 1u].data[0] == 0xf3u &&
               messages[base + 1u].data[1] == 0x6au);
    }

    puts("wheel-ffb-backend tests: PASS (startup, duration, periodic, rumble, constant, spring/damper/inertia, ramp F0/F1, F2/F3, mocked transport)");
    return 0;
}
