#include "ffb_backend.h"

#include "ffb_engine.h"
#include "ffb_wheel_backend.h"
#include "ffb_midi.h"
#include "ffb_transport.h"
#include "usb_report_ids.h"

static const uint8_t effect_type_usb_to_midi[] = {
    MIDI_ET_NONE,
    MIDI_ET_CONSTANT,
    MIDI_ET_RAMP,
    MIDI_ET_SQUARE,
    MIDI_ET_SINE,
    MIDI_ET_TRIANGLE,
    MIDI_ET_SAWTOOTHUP,
    MIDI_ET_SAWTOOTHDOWN,
    MIDI_ET_SPRING,
    MIDI_ET_DAMPER,
    MIDI_ET_INERTIA,
    MIDI_ET_FRICTION
};

static device_profile_t active_profile = DEVICE_PROFILE_UNKNOWN;

bool ffb_backend_select(device_profile_t profile)
{
    if (!device_profile_set(profile)) {
        active_profile = DEVICE_PROFILE_UNKNOWN;
        return false;
    }

    if (profile == DEVICE_PROFILE_SIDEWINDER_FFP) {
        active_profile = profile;
        ffb_midi_reset_allocator();
        ffb_engine_init();
        return true;
    }

    if (profile == DEVICE_PROFILE_SIDEWINDER_WHEEL) {
        active_profile = profile;
        ffb_wheel_backend_init();
        return true;
    }

    /* Precision Pro and classic GamePad are input-only personalities. Keep
     * the selected profile active so the USB callbacks and input path know
     * which controller is attached, but never initialize or dispatch an FFB
     * engine for either device. */
    if (profile == DEVICE_PROFILE_PRECISION_PRO ||
        profile == DEVICE_PROFILE_GAMEPAD) {
        active_profile = profile;
        return true;
    }

    active_profile = DEVICE_PROFILE_UNKNOWN;
    return false;
}

void ffb_backend_init(void)
{
    (void)ffb_backend_select(device_profile_get());
}

void ffb_backend_device_ready(void)
{
    if (active_profile == DEVICE_PROFILE_SIDEWINDER_WHEEL)
        ffb_wheel_backend_device_ready();
}

device_profile_t ffb_backend_active_profile(void)
{
    return active_profile;
}

void ffb_backend_set_autocenter(bool enabled)
{
    if (active_profile == DEVICE_PROFILE_SIDEWINDER_FFP)
        ffb_midi_set_autocenter(enabled);
    /* Wheel auto-centre is established by its own startup F3/F1 sequence. */
    (void)enabled;
}

void ffb_backend_host_suspended(void)
{
    static const uint8_t stop_all[1] = {3u}; /* PID Device Control: Stop All Effects */
    if (active_profile == DEVICE_PROFILE_SIDEWINDER_FFP)
        ffb_engine_handle_output(REPORT_ID_OUTPUT_DEVICE_CONTROL, stop_all, 1u);
    else if (active_profile == DEVICE_PROFILE_SIDEWINDER_WHEEL)
        ffb_wheel_backend_stop_all();
}

void ffb_backend_host_detached(void)
{
    static const uint8_t reset[1] = {4u}; /* PID Device Control: Reset */
    if (active_profile == DEVICE_PROFILE_SIDEWINDER_FFP) {
        ffb_transport_discard_pending();
        ffb_engine_handle_output(REPORT_ID_OUTPUT_DEVICE_CONTROL, reset, 1u);
    } else if (active_profile == DEVICE_PROFILE_SIDEWINDER_WHEEL) {
        ffb_transport_discard_pending();
        ffb_wheel_backend_stop_all();
    }
}

void ffb_backend_handle_output(uint8_t report_id,
                               const uint8_t *buffer,
                               uint16_t length)
{
    if (active_profile == DEVICE_PROFILE_SIDEWINDER_FFP)
        ffb_engine_handle_output(report_id, buffer, length);
    else if (active_profile == DEVICE_PROFILE_SIDEWINDER_WHEEL)
        ffb_wheel_backend_handle_output(report_id, buffer, length);
}

uint16_t ffb_backend_get_feature(uint8_t report_id,
                                 uint8_t *buffer,
                                 uint16_t buffer_length)
{
    if (!buffer || buffer_length < 4u)
        return 0u;

    if (active_profile == DEVICE_PROFILE_SIDEWINDER_WHEEL)
        return ffb_wheel_backend_get_feature(report_id, buffer, buffer_length);

    if (active_profile != DEVICE_PROFILE_SIDEWINDER_FFP)
        return 0u;

    if (report_id == REPORT_ID_FEATURE_BLOCK_LOAD) {
        buffer[0] = ffb_midi_last_assigned_effect_id();
        buffer[1] = ffb_midi_last_add_succeeded() ? 1u : 2u;
        buffer[2] = (uint8_t)ffb_midi_get_num_available_effects();
        buffer[3] = 0u;
        return 4u;
    }

    if (report_id == REPORT_ID_FEATURE_POOL_REPORT) {
        buffer[0] = EFFECT_MEMORY_SIZE;
        buffer[1] = 0u;
        buffer[2] = MAX_SIMULTANEOUS_EFFECTS;
        buffer[3] = 0xffu;
        return 4u;
    }

    return 0u;
}

void ffb_backend_set_feature(uint8_t report_id,
                             const uint8_t *buffer,
                             uint16_t buffer_length)
{
    if (!buffer || buffer_length < 1u ||
        report_id != REPORT_ID_FEATURE_CREATE_NEW_EFFECT)
        return;

    if (active_profile == DEVICE_PROFILE_SIDEWINDER_WHEEL) {
        ffb_wheel_backend_set_feature(report_id, buffer, buffer_length);
        return;
    }

    if (active_profile != DEVICE_PROFILE_SIDEWINDER_FFP)
        return;

    uint8_t effect_type = buffer[0];
    if (effect_type >= sizeof(effect_type_usb_to_midi))
        return;

    Effect effect = {
        .play_immediately = false,
        .type = (MidiEffectType)effect_type_usb_to_midi[effect_type],
        .duration = 0,
        .button_mask = 0,
        .direction = 0,
        .gain = 0x7f,
        .sample_rate = 100,
        .attack_level = 0x7f,
        .sustain_level = 0x7f,
        .fade_level = 0x7f,
        .attack_time = 0,
        .fade_time = 0,
        .frequency = 1,
        .amplitude = 0x7f,
        .strength_x = 0,
        .strength_y = 0,
        .offset_x = 0,
        .offset_y = 0
    };

    (void)ffb_midi_define_effect(&effect);
}
