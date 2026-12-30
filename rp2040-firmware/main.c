#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
#include <stdio.h>
#include <stdarg.h>
#endif

#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "hardware/gpio.h"
#include "hardware/uart.h"
#include "hardware/irq.h"
#include "hardware/dma.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "tusb.h"
#include "link_timing.h"
#include "retrigger_gap.h"
#include "debug_serial.h"

#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
#include "sidewinder_probe_diag.pio.h"
#else
#include "sidewinder_probe.pio.h"
#endif
#include "ffb_handshake.pio.h"
#include "read_joystick.pio.h"
#include "read_joystick_rising.pio.h"
#include "read_wheel.pio.h"
#include "read_wheel_rising.pio.h"
#include "read_extra_controllers.pio.h"
#include "config.h"
#include "joystick_report.h"
#include "input_filter.h"
#include "input_device.h"
#include "device_profile.h"

#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
#define AUTO_DIAG_REPORT_SIZE 15u
#endif
#include "usb_report_ids.h"
#include "sidewinder_detect.h"
#include "ffb_transport.h"
#include "ffb_backend.h"

#if PIN_CLK != 3
#error "Sidewinder PIO programs currently use absolute GPIO 3 for GamePort clock"
#endif

#define SW_MAX_PACKET_SAMPLES 200u
#define SW_PACKET_GAP_US      250u
#define SW_CAPTURE_TIMEOUT_US 6000u
#define SW_ID_START_TIMEOUT_US 200u
#define SW_RETRY_DELAY_US     100000u

#if !defined(SIDEWIBER_AUTO_DIAGNOSTIC)
static volatile sidewiber_report_t report;
static volatile sidewiber_report_t gamepad_reports[4];
static volatile bool wheel_valid_frame_seen;
static bool wheel_backend_notified;

/* The PIO IRQ writes `report`/`gamepad_reports` while hid_task() reads them.
 * report_seq is a seqlock: odd while the IRQ is mid-update, bumped to the next
 * even value afterwards, so the reader can retry instead of sending a frame
 * that mixes two packets. last_frame_us records the last *valid* packet and
 * lets hid_task() stop reporting held inputs once the controller goes silent. */
static volatile uint32_t report_seq;
static volatile uint32_t last_frame_us;
/* Bumped for every valid packet. hid_task() sends a HID report only when this
 * has moved (or the stale flag or the filtered output changed), so the USB
 * report rate follows the real GamePort poll rate instead of a fixed 1 kHz of
 * repeated reports. */
static volatile uint32_t report_fresh;
#define SW_INPUT_STALE_US 500000u

/* Leaky-bucket link quality. A healthy controller occasionally produces a bad
 * frame; a half-unplugged or noisy port produces many (and some junk frames
 * still pass parity). Bad frames add SW_LINK_BAD, good frames remove
 * SW_LINK_GOOD, so the link is declared bad only above ~25% bad frames. While
 * bad, frames do not count as fresh and the host sees the stale/neutral
 * report. input_frames_seen gates the disconnect restart so a controller that
 * never worked cannot cause a reboot loop. */
static volatile uint8_t link_penalty;
#define SW_FFP_PARITY_TRUST 32u
static uint8_t ffp_parity_good;
static volatile bool input_frames_seen;
#define SW_LINK_BAD   3u
#define SW_LINK_GOOD  1u
#define SW_LINK_LIMIT 96u

/* Precision Pro and classic GamePad have no force-feedback backend. Their
 * runtime readers push one clock sample per 32-bit FIFO word; DMA drains the
 * PIO FIFO so the CPU never has to service individual GamePort clock edges. */
/* Four chained GamePads need up to 60 samples in the 1-bit fallback. */
static uint32_t stream_sample_words[64];
static uint8_t stream_sample_bytes[64];
static uint16_t stream_sample_count;
static uint8_t stream_sample_mode;
static int stream_dma_channel = -1;
static dma_channel_config stream_dma_config;
#endif
static bool usb_started;
static bool digital_mode_enable_sent;
static uint8_t digital_mode_attempts; /* sequences sent since boot (saturates) */
/* A GamePad answer is trusted once the same sample count has come back on
 * consecutive scans: a chain whose second pad is slow to power up first shows
 * the samples of one pad only. */
#define SW_GAMEPAD_CONFIRM_SCANS 3u
#define SW_GAMEPAD_CONFIRM_GIVE_UP 40u
static uint16_t gamepad_stable_value;
static uint8_t gamepad_stable_n;
static uint8_t gamepad_confirm_tries;
/* ID queries to try on a three-bit 3/4-pad chain before trusting its parity. */
#define SW_GAMEPAD_CHAIN_ID_TRIES 3u
static uint8_t gamepad_chain_id_tries;

#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
/* Early-attached CDC-only diagnostic telemetry. USB enumeration is deliberately
 * independent of controller classification, so an unsupported/undetected
 * GamePad still exposes the discovery scans needed to debug it. */
static volatile uint32_t serial_diag_scans;
static volatile uint32_t serial_diag_normal_done;
static volatile uint32_t serial_diag_classifications;
static volatile uint32_t serial_diag_gamepad_packets;
static volatile uint32_t serial_diag_gamepad_valid;
static volatile uint32_t serial_diag_gamepad_invalid;
static volatile uint8_t serial_diag_event;
static volatile uint8_t serial_diag_candidate;
static volatile uint8_t serial_diag_mode;
static volatile uint8_t serial_diag_stage;
static volatile uint16_t serial_diag_last_normal_count;
static volatile uint16_t serial_diag_last_id_count;
static volatile uint16_t serial_diag_last_sample_count;
static uint8_t serial_diag_last_samples[48];
static uint32_t serial_diag_emit_ms;
static bool serial_diag_banner_sent;
static bool serial_diag_connected_last;
static uint16_t serial_diag_gamepad_buttons;
static uint16_t serial_diag_gamepad_x;
static uint16_t serial_diag_gamepad_y;

static const char *serial_diag_profile_name(device_profile_t profile)
{
    switch (profile) {
        case DEVICE_PROFILE_SIDEWINDER_FFP: return "FFP";
        case DEVICE_PROFILE_SIDEWINDER_WHEEL: return "WHEEL";
        case DEVICE_PROFILE_PRECISION_PRO: return "PRECISION_PRO";
        case DEVICE_PROFILE_GAMEPAD: return "GAMEPAD";
        default: return "UNKNOWN";
    }
}

static void serial_diag_writef(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

static void serial_diag_writef(const char *format, ...)
{
    if (!tud_cdc_connected())
        return;
    char line[384];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (length <= 0)
        return;
    if ((size_t)length >= sizeof(line))
        length = (int)sizeof(line) - 1;
    if (tud_cdc_write_available() < (uint32_t)length)
        return;
    (void)tud_cdc_write(line, (uint32_t)length);
    (void)tud_cdc_write_flush();
}

static void serial_diag_task(void);
#endif

static PIO const gameport_pio = pio0;
static const uint gameport_sm = 0u;
static uint probe_program_offset;
static uint32_t probe_started_us;
static uint32_t probe_last_sample_us;
static uint8_t probe_samples[SW_MAX_PACKET_SAMPLES];
#if !defined(SIDEWIBER_AUTO_DIAGNOSTIC)
static bool probe_program_loaded;
#endif
static uint16_t probe_sample_count;
static uint16_t normal_sample_count;
static uint8_t normal_samples[SW_MAX_PACKET_SAMPLES];
static bool probe_active;
static volatile bool probe_is_identification;
static bool probe_id_clock_started;
static bool probe_kick_sent;
static bool probe_id_payload_started;
static uint8_t identification_attempt;
static uint32_t next_probe_start_us;

#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
static void serial_diag_task(void)
{
    const bool connected = tud_cdc_connected();
    if (!connected) {
        serial_diag_connected_last = false;
        return;
    }
    if (!serial_diag_connected_last) {
        serial_diag_banner_sent = false;
        serial_diag_emit_ms = 0u;
    }
    serial_diag_connected_last = true;

    const uint32_t now_ms = to_ms_since_boot(get_absolute_time());
    if (!serial_diag_banner_sent) {
        serial_diag_writef("# Sidewiber 0.5.8 AUTO DISCOVERY\r\n");
        serial_diag_writef("# CSV: uptime_ms,profile,event,scans,normal_done,classifications,normal_n,id_n,candidate,mode,stage,digital_mode_sent,probe_active,probe_id,probe_count,sm_enabled,pc,rx_fifo,tx_fifo,clk,trig,raw3,d0,runtime_packets,runtime_valid,runtime_invalid,gp_buttons,gp_x,gp_y\r\n");
        serial_diag_banner_sent = true;
    }
    if ((uint32_t)(now_ms - serial_diag_emit_ms) < 100u)
        return;
    serial_diag_emit_ms = now_ms;

    uint32_t irq_state = save_and_disable_interrupts();
    const uint32_t scans = serial_diag_scans;
    const uint32_t normal_done = serial_diag_normal_done;
    const uint32_t classifications = serial_diag_classifications;
    const uint32_t gp_packets = serial_diag_gamepad_packets;
    const uint32_t gp_valid = serial_diag_gamepad_valid;
    const uint32_t gp_invalid = serial_diag_gamepad_invalid;
    const uint8_t event = serial_diag_event;
    const uint8_t candidate = serial_diag_candidate;
    const uint8_t mode = serial_diag_mode;
    const uint8_t stage = serial_diag_stage;
    const uint16_t normal_n = serial_diag_last_normal_count;
    const uint16_t id_n = serial_diag_last_id_count;
    const uint16_t sample_n = serial_diag_last_sample_count;
    uint8_t samples[48];
    memcpy(samples, serial_diag_last_samples, sizeof(samples));
    const uint16_t buttons = serial_diag_gamepad_buttons;
    const uint16_t x = serial_diag_gamepad_x;
    const uint16_t y = serial_diag_gamepad_y;
    restore_interrupts(irq_state);

    char raw3[49];
    char d0[49];
    static const char hex[] = "0123456789ABCDEF";
    const uint16_t n = sample_n > 48u ? 48u : sample_n;
    for (uint16_t i = 0u; i < n; ++i) {
        raw3[i] = hex[samples[i] & 0x07u];
        d0[i] = (samples[i] & 0x01u) ? '1' : '0';
    }
    raw3[n] = '\0';
    d0[n] = '\0';

    const bool sm_enabled = (gameport_pio->ctrl & (1u << gameport_sm)) != 0u;
    const uint pc = pio_sm_get_pc(gameport_pio, gameport_sm);
    const uint rx_level = pio_sm_get_rx_fifo_level(gameport_pio, gameport_sm);
    const uint tx_level = pio_sm_get_tx_fifo_level(gameport_pio, gameport_sm);
    serial_diag_writef(
        "STAT,%lu,%s,%u,%lu,%lu,%lu,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%s,%s,%lu,%lu,%lu,%u,%u,%u\r\n",
        (unsigned long)now_ms, serial_diag_profile_name(device_profile_get()),
        (unsigned)event, (unsigned long)scans,
        (unsigned long)normal_done, (unsigned long)classifications,
        (unsigned)normal_n, (unsigned)id_n, (unsigned)candidate,
        (unsigned)mode, (unsigned)stage, (unsigned)digital_mode_attempts,
        (unsigned)probe_active, (unsigned)probe_is_identification,
        (unsigned)probe_sample_count, (unsigned)sm_enabled, (unsigned)pc,
        (unsigned)rx_level, (unsigned)tx_level, (unsigned)gpio_get(PIN_CLK),
        (unsigned)gpio_get(PIN_TRIGGER), raw3, d0,
        (unsigned long)gp_packets, (unsigned long)gp_valid,
        (unsigned long)gp_invalid, (unsigned)buttons, (unsigned)x, (unsigned)y);
}
#endif

#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
/* Diagnostic-only state exported through the existing 9-byte FFP input
 * report. No force-feedback backend is selected in this mode. */
enum {
    DIAG_STAGE_BOOT = 0,
    DIAG_STAGE_NORMAL_CAPTURE = 1,
    DIAG_STAGE_NORMAL_PACKET_DONE = 2,
    DIAG_STAGE_WAIT_ID_CLOCK = 3,
    DIAG_STAGE_ID_CLOCK_READY = 4,
    DIAG_STAGE_SECOND_TRIGGER_SENT = 5,
    DIAG_STAGE_ID_CAPTURE = 6,
    DIAG_STAGE_ID_PACKET_DONE = 7,
    DIAG_STAGE_FFP_VALID = 8,
    DIAG_STAGE_WHEEL_VALID = 9,
    DIAG_STAGE_OTHER_MODEL = 10,
    DIAG_STAGE_CLASSIFIER_REJECTED = 11,
    DIAG_STAGE_NORMAL_TIMEOUT = 12,
    DIAG_STAGE_ID_CLOCK_TIMEOUT = 13,
    DIAG_STAGE_SECOND_TRIGGER_TIMEOUT = 14,
    DIAG_STAGE_ID_EMPTY_TIMEOUT = 15,
    DIAG_STAGE_NORMAL_TOO_SHORT = 16,
    DIAG_STAGE_ID_TAIL_TIMEOUT = 17,
    DIAG_STAGE_ID_CAPTURE_TIMEOUT = 18,
    DIAG_STAGE_PRECISION_VALID = 19,
    DIAG_STAGE_GAMEPAD_VALID = 20
};
static uint16_t diagnostic_normal_count;
static uint16_t diagnostic_id_count;
static uint8_t diagnostic_stage = DIAG_STAGE_BOOT;
static uint8_t diagnostic_candidate;
static bool diagnostic_classified;
static bool diagnostic_validated;
static bool diagnostic_timeout;
/* Keep diagnostic metadata and the raw packet from the same completed scan.
 * hid_task() runs independently of discovery retries; rebuilding the payload
 * from mutable normal_samples there can otherwise pair a later packet with an
 * earlier validation result. */
static uint8_t diagnostic_snapshot_cache[AUTO_DIAG_REPORT_SIZE];
static bool diagnostic_snapshot_valid;

static void diagnostic_publish_snapshot(const uint8_t *samples,
                                        uint16_t sample_count)
{
    uint8_t snapshot[AUTO_DIAG_REPORT_SIZE] = {0};
    uint16_t flags = 0u;
    uint64_t raw_packet = 0u;

    if (probe_active)                    flags |= (1u << 0);
    if (probe_is_identification)         flags |= (1u << 1);
    if (probe_id_clock_started)          flags |= (1u << 2);
    if (probe_kick_sent)                 flags |= (1u << 3);
    if (probe_is_identification && probe_id_payload_started)
                                             flags |= (1u << 4);
    if (diagnostic_classified)           flags |= (1u << 5);
    if (diagnostic_validated)            flags |= (1u << 6);
    if (diagnostic_timeout)              flags |= (1u << 7);
    if (gpio_get(PIN_TRIGGER))           flags |= (1u << 8);
    if (gpio_get(PIN_CLK))               flags |= (1u << 9);
    if (digital_mode_enable_sent)        flags |= (1u << 10);

    snapshot[0] = (uint8_t)flags;
    snapshot[1] = (uint8_t)(flags >> 8);
    snapshot[2] = (uint8_t)diagnostic_normal_count;
    snapshot[3] = (uint8_t)(diagnostic_normal_count >> 8);
    snapshot[4] = (uint8_t)diagnostic_id_count;
    snapshot[5] = (uint8_t)(diagnostic_id_count >> 8);
    snapshot[6] = diagnostic_stage;
    snapshot[7] = diagnostic_candidate;
    snapshot[8] = (uint8_t)(identification_attempt + 1u);

    /* Use the same chronological bit numbering as the input decoder. */
    if (samples != NULL) {
        if (sample_count == 16u || sample_count == 11u) {
            for (size_t i = 0u; i < sample_count && i < 16u; ++i)
                raw_packet |= (uint64_t)(samples[i] & 0x07u) << (i * 3u);
        } else {
            for (size_t i = 0u; i < sample_count && i < 48u; ++i)
                raw_packet |= (uint64_t)(samples[i] & 0x01u) << i;
        }
    }
    for (size_t i = 0u; i < 6u; ++i)
        snapshot[9u + i] = (uint8_t)(raw_packet >> (i * 8u));

    memcpy(diagnostic_snapshot_cache, snapshot, sizeof(snapshot));
    diagnostic_snapshot_valid = true;
}
#endif

static inline bool deadline_reached(uint32_t now, uint32_t deadline)
{
    return (int32_t)(now - deadline) >= 0;
}

/* PIO owns the SideWinder trigger and clock timing during discovery.
 * Necroware's readID() strategy schedules the second trigger from clock
 * positions, so no GPIO interrupt is used for clock counting or A0 timing. */
static void clear_probe_irqs(void)
{
    pio_interrupt_clear(gameport_pio, 1u);
    pio_interrupt_clear(gameport_pio, 2u);
    pio_interrupt_clear(gameport_pio, 3u);
    pio_interrupt_clear(gameport_pio, 4u);
    pio_interrupt_clear(gameport_pio, 5u);
}

static void start_probe_capture(bool identification)
{
    pio_sm_set_enabled(gameport_pio, gameport_sm, false);
    pio_sm_clear_fifos(gameport_pio, gameport_sm);
    clear_probe_irqs();
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
    sidewinder_probe_diag_program_init(gameport_pio, gameport_sm,
                                       probe_program_offset, 2000000u,
                                       PIN_TRIGGER, PIN_CLK, PIN_D0, PIN_D1, PIN_D2);
#else
    /* Match the physically validated 2MHz diagnostic probe. At 1MHz the
     * sample-after-rising instruction ran 1us after the edge, while the
     * diagnostic capture sampled after 0.5us. Keep both production and
     * diagnostic AUTO discovery on the same sampling phase. */
    sidewinder_probe_program_init(gameport_pio, gameport_sm,
                                  probe_program_offset, 2000000u,
                                  PIN_TRIGGER, PIN_CLK, PIN_D0, PIN_D1, PIN_D2);
#endif

    /* Necroware's cooldown() holds the trigger low for 3ms before every
     * readBits() call. Set the PIO output low while the SM is stopped, then
     * wait before the initial 20us pulse. The trigger remains an output for
     * the whole alternative ID sequence; it is not released for A0 input. */
    pio_sm_set_pins_with_mask(gameport_pio, gameport_sm, 0u,
                              (1u << PIN_TRIGGER));
    busy_wait_us(3000u);

    /* First TX byte is 0 for normal capture and 1 for ID capture. For ID,
     * the second word supplies rise-position and tail-skip loop counts. */
    pio_sm_put_blocking(gameport_pio, gameport_sm,
                        identification ? 1u : 0u);
    if (identification) {
        const uint8_t rise = (uint8_t)(normal_sample_count / 2u - 1u);
        const uint8_t fall = (uint8_t)(rise + 2u);
        const uint8_t tail_skip = (uint8_t)(normal_sample_count - (fall + 1u));
        const uint32_t timing = (uint32_t)rise |
            ((uint32_t)(tail_skip - 1u) << 8);
        pio_sm_put_blocking(gameport_pio, gameport_sm, timing);
    }

    probe_sample_count = 0u;
    probe_started_us = time_us_32();
    probe_last_sample_us = probe_started_us;
    probe_is_identification = identification;
    probe_id_clock_started = false;
    probe_kick_sent = false;
    probe_id_payload_started = !identification;
    probe_active = true;
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
    if (identification) {
        diagnostic_stage = DIAG_STAGE_WAIT_ID_CLOCK;
        diagnostic_id_count = 0u;
    } else {
        diagnostic_stage = DIAG_STAGE_NORMAL_CAPTURE;
        diagnostic_normal_count = 0u;
        diagnostic_id_count = 0u;
        diagnostic_candidate = DEVICE_PROFILE_UNKNOWN;
        diagnostic_classified = false;
        diagnostic_validated = false;
        diagnostic_timeout = false;
    }
#endif
    pio_sm_set_enabled(gameport_pio, gameport_sm, true);
}

static void stop_probe_capture(void)
{
    pio_sm_set_enabled(gameport_pio, gameport_sm, false);
    pio_sm_clear_fifos(gameport_pio, gameport_sm);
    clear_probe_irqs();
    probe_active = false;
}

static void drain_probe_fifo(void)
{
    while (pio_sm_get_rx_fifo_level(gameport_pio, gameport_sm) != 0u) {
        uint32_t word = pio_sm_get(gameport_pio, gameport_sm);
        uint8_t sample = (uint8_t)((word >> 29) & 0x07u);

        if (probe_is_identification && !probe_id_payload_started)
            continue;

        if (probe_sample_count < SW_MAX_PACKET_SAMPLES) {
            probe_samples[probe_sample_count++] = sample;
            probe_last_sample_us = time_us_32();
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
            if (probe_is_identification)
                diagnostic_id_count = probe_sample_count;
            else
                diagnostic_normal_count = probe_sample_count;
#endif
        }
    }
}

#if !defined(SIDEWIBER_AUTO_DIAGNOSTIC)
static bool selected_supported_profile(device_profile_t profile)
{
    return profile == DEVICE_PROFILE_SIDEWINDER_FFP ||
           profile == DEVICE_PROFILE_SIDEWINDER_WHEEL ||
           profile == DEVICE_PROFILE_PRECISION_PRO ||
           profile == DEVICE_PROFILE_GAMEPAD;
}

static inline void report_write_begin(void)
{
    ++report_seq;
    __dmb();
}

static inline void report_write_end(bool valid)
{
    uint16_t penalty = link_penalty;
    __dmb();
    if (valid) {
        penalty = (penalty > SW_LINK_GOOD) ? (uint16_t)(penalty - SW_LINK_GOOD) : 0u;
    } else {
        penalty = (uint16_t)(penalty + SW_LINK_BAD);
        if (penalty > 255u)
            penalty = 255u;
    }
    link_penalty = (uint8_t)penalty;
    DBG_INC(frames);
    if (valid) { DBG_INC(valid); DBG_INC(valid_total); }
    else { DBG_INC(invalid); DBG_INC(invalid_total); }
    DBG_SET(penalty, (uint8_t)penalty);
    if (valid && penalty < SW_LINK_LIMIT) {
        last_frame_us = time_us_32();
        input_frames_seen = true;
    }
    if (valid)
        ++report_fresh;
    ++report_seq;
}

static void report_snapshot(sidewiber_report_t *main_out,
                            sidewiber_report_t pads_out[4])
{
    uint32_t before;
    uint32_t after;
    do {
        before = report_seq;
        __dmb();
        memcpy(main_out, (const void *)&report, sizeof(*main_out));
        memcpy(pads_out, (const void *)gamepad_reports, sizeof(gamepad_reports));
        __dmb();
        after = report_seq;
    } while ((before & 1u) != 0u || before != after);
}

/* Age of the newest valid frame. The IRQ updates last_frame_us at any time, so
 * read it before the clock and never let a newer stamp wrap into a huge age
 * (see link_timing.h). */
static uint32_t frame_age_us(void)
{
    const uint32_t stamp = last_frame_us;
    return sw_age_us(time_us_32(), stamp);
}

static bool input_is_stale(void)
{
    return frame_age_us() > SW_INPUT_STALE_US;
}

#if defined(SIDEWIBER_DEBUG_SERIAL)
uint32_t sw_debug_frame_age_ms(void)
{
    return frame_age_us() / 1000u;
}
#endif

/* The DMA block should be finished a few bus cycles after the PIO's final
 * PUSH. If it is not (misaligned FIFO, controller glitch), give up after a
 * bounded wait instead of spinning forever inside the IRQ handler, which
 * would freeze USB and require a physical replug. */
static bool stream_dma_wait_bounded(void)
{
    for (uint32_t guard = 20000u; guard != 0u; --guard) {
        if (!dma_channel_is_busy((uint)stream_dma_channel))
            return true;
    }
    return false;
}

static void stream_dma_start(void)
{
    dma_channel_set_write_addr((uint)stream_dma_channel, stream_sample_words, false);
    dma_channel_set_trans_count((uint)stream_dma_channel, stream_sample_count, true);
}

static void stream_dma_init(void)
{
    stream_dma_channel = dma_claim_unused_channel(true);
    stream_dma_config = dma_channel_get_default_config((uint)stream_dma_channel);
    channel_config_set_transfer_data_size(&stream_dma_config, DMA_SIZE_32);
    channel_config_set_read_increment(&stream_dma_config, false);
    channel_config_set_write_increment(&stream_dma_config, true);
    channel_config_set_dreq(&stream_dma_config,
                            pio_get_dreq(gameport_pio, gameport_sm, false));
    dma_channel_configure((uint)stream_dma_channel, &stream_dma_config,
                          stream_sample_words,
                          &gameport_pio->rxf[gameport_sm],
                          stream_sample_count, false);
    stream_dma_start();
}

static void joystick_read_irq(void)
{
    const uint sm = gameport_sm;
    device_profile_t profile = device_profile_get();
    bool valid = false;

    DBG_FRAME(time_us_32());

    /* Precision Pro and the classic GamePad use per-sample DMA capture. Both
     * Precision Pro transport modes are sampled after rising clock edges,
     * matching Necroware's reference reader. FFB Pro retains its separate,
     * hardware-proven fixed two-word PIO path. */
    if (profile == DEVICE_PROFILE_GAMEPAD ||
        profile == DEVICE_PROFILE_PRECISION_PRO) {
        /* PIO has pushed the complete packet and raised IRQ 0. DMA may be a
         * few bus cycles behind the final PUSH, so wait for its finite block
         * before decoding. Re-arm it before clearing the PIO IRQ. */
        if (!stream_dma_wait_bounded()) {
            dma_channel_abort((uint)stream_dma_channel);
            pio_sm_clear_fifos(gameport_pio, sm);
            stream_dma_start();
            pio_interrupt_clear(gameport_pio, 0u);
            return;
        }
        for (uint16_t i = 0u; i < stream_sample_count; ++i) {
            stream_sample_bytes[i] = (stream_sample_mode == 3u) ?
                (uint8_t)((stream_sample_words[i] >> 29) & 0x07u) :
                (uint8_t)((stream_sample_words[i] >> 31) & 0x01u);
        }

        DBG_SAMPLES(stream_sample_bytes, stream_sample_count);
        report_write_begin();
        if (profile == DEVICE_PROFILE_PRECISION_PRO) {
            valid = input_device_decode_precision_samples(stream_sample_bytes,
                                                           stream_sample_count,
                                                           &report);
        } else {
            valid = input_device_decode_gamepad_chain_samples(
                stream_sample_bytes, stream_sample_count, stream_sample_mode,
                device_profile_get_gamepad_count(), gamepad_reports);
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
            ++serial_diag_gamepad_packets;
            if (valid) {
                ++serial_diag_gamepad_valid;
                serial_diag_gamepad_buttons = gamepad_reports[0].buttons;
                serial_diag_gamepad_x = gamepad_reports[0].x;
                serial_diag_gamepad_y = gamepad_reports[0].y;
            } else {
                ++serial_diag_gamepad_invalid;
            }
#endif
        }
        /* Invalid packets leave the previous report untouched. */
        report_write_end(valid);
        stream_dma_start();
        pio_interrupt_clear(gameport_pio, 0u);
        return;
    }

    if (pio_sm_get_rx_fifo_level(gameport_pio, sm) < 2u) {
        pio_interrupt_clear(gameport_pio, 0u);
        return;
    }

    uint32_t first = pio_sm_get(gameport_pio, sm);
    uint32_t second = pio_sm_get(gameport_pio, sm);
    DBG_SET(last_first, first);
    DBG_SET(last_second, second);

    report_write_begin();
    if (profile == DEVICE_PROFILE_SIDEWINDER_WHEEL) {
        valid = input_device_decode_wheel_fifo_words(first, second, &report);
        if (valid)
            wheel_valid_frame_seen = true;
    } else if (profile == DEVICE_PROFILE_SIDEWINDER_FFP) {
        uint64_t raw = ((uint64_t)second << 16) | (uint64_t)(first >> 8);
        const bool parity_ok = input_device_validate_ffp_raw(raw);
        if (parity_ok) {
            DBG_INC(ffp_par_ok);
            if (ffp_parity_good < SW_FFP_PARITY_TRUST)
                ++ffp_parity_good;
        } else {
            DBG_INC(ffp_par_bad);
        }
        DBG_SET(ffp_trusted, ffp_parity_good >= SW_FFP_PARITY_TRUST);
#if defined(SIDEWIBER_FFP_RUNTIME_PARITY)
        /* Strict: drop every frame that fails parity from the first one. */
        valid = parity_ok && input_device_decode_raw(profile, raw, &report);
#else
        /* A disconnected or unpowered FFB Pro still clocks out frames, which
         * used to be shown as valid input forever. Once this controller has
         * proven (SW_FFP_PARITY_TRUST good frames) that its frames pass the
         * odd-parity check, frames that fail it are discarded and count as
         * bad link frames. Until then every frame is shown as before, so an
         * unexpected frame layout can never blank a working stick. */
        if (ffp_parity_good >= SW_FFP_PARITY_TRUST && !parity_ok)
            valid = false;
        else
            valid = input_device_decode_raw(profile, raw, &report);
#endif
    }
    report_write_end(valid);

    pio_interrupt_clear(gameport_pio, 0u);
}
#endif

#if !defined(SIDEWIBER_AUTO_DIAGNOSTIC)
/* Remote wakeup: only wake a suspended host for a *new* button/hat/direction
 * press relative to the state when the bus went idle. The original code
 * signalled resume on every loop pass while suspended, which can wake the
 * host straight back up (when it has armed this device for wake) and also
 * fires on stuck or held inputs. */
static uint32_t wake_baseline[4];
static bool wake_baseline_valid;
static uint32_t wake_last_try_us;

static void wake_activity(uint32_t out[4])
{
    sidewiber_report_t cur;
    sidewiber_report_t pads[4];
    report_snapshot(&cur, pads);
    memset(out, 0, 4u * sizeof(out[0]));
    if (device_profile_get() == DEVICE_PROFILE_GAMEPAD) {
        const uint8_t count = device_profile_get_gamepad_count();
        for (uint8_t pad = 0u; pad < count && pad < 4u; ++pad) {
            out[pad] = pads[pad].buttons;
            if (pads[pad].x != 511u) out[pad] |= (1u << 16);
            if (pads[pad].y != 511u) out[pad] |= (1u << 17);
        }
    } else {
        out[0] = cur.buttons;
        if (cur.hat != 0u) out[0] |= (1u << 16);
    }
}

static void suspended_wake_task(void)
{
    uint32_t now_state[4];
    wake_activity(now_state);
    if (!wake_baseline_valid) {
        memcpy(wake_baseline, now_state, sizeof(wake_baseline));
        wake_baseline_valid = true;
        return;
    }
    bool pressed = false;
    for (unsigned i = 0u; i < 4u; ++i) {
        if ((now_state[i] & ~wake_baseline[i]) != 0u)
            pressed = true;
        wake_baseline[i] &= now_state[i]; /* released bits can re-arm */
    }
    if (!pressed)
        return;
    const uint32_t now = time_us_32();
    if ((uint32_t)(now - wake_last_try_us) < 100000u)
        return;
    wake_last_try_us = now;
    (void)tud_remote_wakeup();
}
#endif

#if defined(SIDEWIBER_RESTART_ON_DISCONNECT) && \
    !defined(SIDEWIBER_AUTO_DIAGNOSTIC) && !defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
/* The controller that was streaming has gone away (cable pulled, unpowered).
 * A Precision Pro / FFB Pro / Wheel needs the full identification and
 * digital-mode handshake again when it returns, and a different controller
 * may be plugged in, which needs a different USB personality. Both are
 * exactly what a cold boot does, so drop off the bus and restart. The host
 * sees the device detach, just as if the controller had been removed. */
#define SW_DISCONNECT_CONFIRM_US 150000u
static void connection_task(void)
{
    static uint32_t suspect_since_us;

    if (!usb_started || !input_frames_seen)
        return;
    if (frame_age_us() < (uint32_t)SIDEWIBER_DISCONNECT_MS * 1000u) {
        suspect_since_us = 0u;
        return;
    }
    /* Never restart on a single observation: require the silence to persist
     * for a further 150 ms, re-measured. */
    const uint32_t now = time_us_32();
    if (suspect_since_us == 0u) {
        suspect_since_us = now | 1u;
        return;
    }
    if (sw_age_us(now, suspect_since_us) < SW_DISCONNECT_CONFIRM_US)
        return;
#if defined(SIDEWIBER_DEBUG_SERIAL)
    DBG_LOG("EVT RESTART: no valid frame for %lu ms (link penalty %u); detaching and re-discovering",
            (unsigned long)(frame_age_us() / 1000u), (unsigned)link_penalty);
    for (int i = 0; i < 6; ++i) { /* let the message reach the terminal */
        tud_task();
        dbg_task();
        busy_wait_ms(10u);
    }
#endif
    (void)tud_disconnect();
    busy_wait_ms(30u);
    watchdog_reboot(0u, 0u, 0u);
    for (;;)
        tight_loop_contents();
}
#endif

#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
static void hid_task(void)
{
    if (!usb_started || tud_suspended()) {
        if (usb_started && tud_suspended())
            tud_remote_wakeup();
        return;
    }
    if (!tud_hid_ready())
        return;

    uint8_t snapshot[AUTO_DIAG_REPORT_SIZE] = {0};
    /* The complete report is latched at classification time so its stage,
     * flags, counts and raw packet always refer to the same scan. */
    if (diagnostic_snapshot_valid)
        memcpy(snapshot, diagnostic_snapshot_cache, sizeof(snapshot));
    (void)tud_hid_n_report(0x00, REPORT_ID_INPUT_JOYSTICK,
                           snapshot, AUTO_DIAG_REPORT_SIZE);
}
#else
/* Fresh-frame HID reporting. A report goes out when a new valid packet has
 * arrived, the stale flag flipped, the filtered output changed, or the host
 * has just (re)started listening - never as a blind repeat of old data.
 * input_filter counts calls (its timers assume about 1 kHz), so it is stepped
 * on a fixed 1 ms tick, independent of the packet rate and of USB readiness. */
#define SW_HID_TICK_US 1000u
static uint32_t hid_sent_fresh[4];
static bool     hid_sent_stale[4];
static bool     hid_sent_valid[4];   /* false: the host must be sent a report */
static uint8_t  hid_sent_data[SIDEWIBER_REPORT_SIZE];
static uint8_t  hid_pending_data[SIDEWIBER_REPORT_SIZE];
static uint32_t hid_pending_fresh;
static bool     hid_pending_stale;
static bool     hid_pending;
static uint32_t hid_tick_us;

/* Suspend, unplug or a fresh enumeration: whatever the host last saw is gone,
 * so the next pass must send the current state even if nothing changed. */
static void hid_invalidate_sent(void)
{
    memset(hid_sent_valid, 0, sizeof(hid_sent_valid));
    hid_pending = false;
}

static void hid_task(void)
{
    if (!usb_started)
        return;
    if (tud_suspended()) {
        hid_invalidate_sent();
        suspended_wake_task();
        return;
    }
    wake_baseline_valid = false;
    if (!tud_ready()) {
        hid_invalidate_sent();
        return;
    }

    const bool stale = input_is_stale();
#if defined(SIDEWIBER_DEBUG_SERIAL)
    {
        static bool prev_stale;
        if (stale != prev_stale) {
            prev_stale = stale;
            DBG_LOG("EVT input %s", stale ? "STALE: sending neutral report" : "fresh again");
        }
    }
#endif
    /* Read the packet counter before the snapshot: a packet that lands in
     * between makes the counter look older than the data, which only causes
     * one extra report, never a missed one. */
    const uint32_t fresh = report_fresh;
    __dmb();

    if (device_profile_get() == DEVICE_PROFILE_GAMEPAD) {
        const uint8_t gamepad_count = device_profile_get_gamepad_count();
        bool need[4] = { false, false, false, false };
        bool any = false;
        for (uint8_t pad = 0u; pad < gamepad_count && pad < 4u; ++pad) {
            need[pad] = !hid_sent_valid[pad] || hid_sent_fresh[pad] != fresh ||
                        hid_sent_stale[pad] != stale;
            any = any || need[pad];
        }
        if (!any)
            return;
        sidewiber_report_t cur;
        sidewiber_report_t pads[4];
        report_snapshot(&cur, pads);
        for (uint8_t pad = 0u; pad < gamepad_count && pad < 4u; ++pad) {
            uint8_t pad_snapshot[SIDEWIBER_REPORT_SIZE];
            if (!need[pad] || !tud_hid_n_ready(pad))
                continue;
            if (stale) { /* controller gone silent: release everything */
                pads[pad].buttons = 0u;
                pads[pad].x = 511u;
                pads[pad].y = 511u;
            }
            input_filter_make_gamepad_snapshot(&pads[pad], pad_snapshot);
            if (tud_hid_n_report(pad, REPORT_ID_INPUT_JOYSTICK,
                                 pad_snapshot, SIDEWIBER_REPORT_SIZE)) {
                hid_sent_fresh[pad] = fresh;
                hid_sent_stale[pad] = stale;
                hid_sent_valid[pad] = true;
                DBG_INC(reports);
            }
        }
        return;
    }

    /* Single-interface devices (FFP, Wheel, Precision Pro). */
    const uint32_t now = time_us_32();
    const uint32_t since_tick = (uint32_t)(now - hid_tick_us);
    if (since_tick >= SW_HID_TICK_US) {
        hid_tick_us = (since_tick >= 5u * SW_HID_TICK_US) ?
                      now : hid_tick_us + SW_HID_TICK_US;

        sidewiber_report_t cur;
        sidewiber_report_t pads[4];
        report_snapshot(&cur, pads);
        uint8_t snapshot[SIDEWIBER_REPORT_SIZE];
        if (stale) { /* release buttons/hat and recentre the stick; leave pedals */
            cur.buttons = 0u;
            cur.hat = 0u;
            cur.x = 512u;
            if (device_profile_get() != DEVICE_PROFILE_SIDEWINDER_WHEEL)
                cur.y = 512u;
        }
        input_filter_make_snapshot_for_profile(&cur, snapshot, device_profile_get());

        if (!hid_sent_valid[0] || hid_sent_fresh[0] != fresh ||
            hid_sent_stale[0] != stale ||
            memcmp(snapshot, hid_sent_data, sizeof(snapshot)) != 0) {
            memcpy(hid_pending_data, snapshot, sizeof(snapshot));
            hid_pending_fresh = fresh;
            hid_pending_stale = stale;
            hid_pending = true;
        } else {
            hid_pending = false;
        }
    }

    if (!hid_pending || !tud_hid_ready())
        return;
    if (tud_hid_n_report(0x00, REPORT_ID_INPUT_JOYSTICK,
                         hid_pending_data, SIDEWIBER_REPORT_SIZE)) {
        memcpy(hid_sent_data, hid_pending_data, sizeof(hid_sent_data));
        hid_sent_fresh[0] = hid_pending_fresh;
        hid_sent_stale[0] = hid_pending_stale;
        hid_sent_valid[0] = true;
        hid_pending = false;
        DBG_INC(reports);
    }
}
#endif

#if !defined(SIDEWIBER_AUTO_DIAGNOSTIC)
static void run_ffp_handshake(void)
{
    uint offset = pio_add_program(gameport_pio, &ffb_handshake_program);
    uint delays[7] = {1000u, 70u, 300u, 150u, 780u, 40u, 590u};
    uint pulses[7] = {1u, 4u, 3u, 2u, 2u, 3u, 2u};

    ffb_handshake_program_init(gameport_pio, gameport_sm, offset,
                               100000u, PIN_TRIGGER);
    /* Start the program before feeding seven command words: the TX FIFO is
     * four entries deep and the PIO pull loop consumes them as we enqueue. */
    pio_sm_set_enabled(gameport_pio, gameport_sm, true);
    for (unsigned i = 0u; i < 7u; ++i) {
        uint32_t word = ((pulses[i] - 1u) << 16) | (delays[i] - 1u);
        pio_sm_put_blocking(gameport_pio, gameport_sm, word);
    }
    sleep_ms(400u);
    pio_sm_set_enabled(gameport_pio, gameport_sm, false);
    pio_sm_clear_fifos(gameport_pio, gameport_sm);
    pio_remove_program(gameport_pio, &ffb_handshake_program, offset);

#ifdef DISABLE_AUTO_CENTER
    ffb_backend_set_autocenter(false);
#endif
}

static bool start_selected_device(device_profile_t profile, uint8_t sample_mode,
                                  uint8_t gamepad_count)
{
    if (!selected_supported_profile(profile))
        return false;
    if (profile == DEVICE_PROFILE_GAMEPAD) {
        if (gamepad_count < 1u || gamepad_count > 4u)
            return false;
    } else {
        gamepad_count = 0u;
    }
    if (!ffb_backend_select(profile))
        return false;

    if (probe_program_loaded) {
        stop_probe_capture();
        pio_remove_program(gameport_pio, &sidewinder_probe_program,
                           probe_program_offset);
        probe_program_loaded = false;
    }

    device_profile_set(profile);
    if (profile == DEVICE_PROFILE_GAMEPAD &&
        !device_profile_set_gamepad_count(gamepad_count))
        return false;
    input_filter_reset();
    memset((void *)&report, 0, sizeof(report));
    memset((void *)gamepad_reports, 0, sizeof(gamepad_reports));
    wheel_valid_frame_seen = false;
    wheel_backend_notified = false;

    if (profile == DEVICE_PROFILE_SIDEWINDER_FFP) {
        run_ffp_handshake();
#if defined(SIDEWIBER_FFP_RISING_EDGE_READER)
        uint offset = pio_add_program(gameport_pio, &read_joystick_rising_program);
        read_joystick_rising_program_init(gameport_pio, gameport_sm, offset, 1000000u,
                                          PIN_TRIGGER, PIN_CLK, PIN_D0, PIN_D1, PIN_D2);
#else
        uint offset = pio_add_program(gameport_pio, &read_joystick_program);
        read_joystick_program_init(gameport_pio, gameport_sm, offset, 1000000u,
                                   PIN_TRIGGER, PIN_CLK, PIN_D0, PIN_D1, PIN_D2);
#endif
        pio_sm_put_blocking(gameport_pio, gameport_sm,
                            sw_gap_count(SIDEWIBER_RETRIGGER_US_FFP, 1000000u));
        DBG_LOG("EVT FFP retrigger gap %u us", (unsigned)SIDEWIBER_RETRIGGER_US_FFP);
    } else if (profile == DEVICE_PROFILE_SIDEWINDER_WHEEL) {
#if defined(SIDEWIBER_WHEEL_RISING_EDGE_READER)
        uint offset = pio_add_program(gameport_pio, &read_wheel_rising_program);
        read_wheel_rising_program_init(gameport_pio, gameport_sm, offset, 1000000u,
                                       PIN_TRIGGER, PIN_CLK, PIN_D0, PIN_D1, PIN_D2);
#else
        uint offset = pio_add_program(gameport_pio, &read_wheel_program);
        read_wheel_program_init(gameport_pio, gameport_sm, offset, 1000000u,
                                PIN_TRIGGER, PIN_CLK, PIN_D0, PIN_D1, PIN_D2);
#endif
        pio_sm_put_blocking(gameport_pio, gameport_sm,
                            sw_gap_count(SIDEWIBER_RETRIGGER_US_WHEEL, 1000000u));
        DBG_LOG("EVT Wheel retrigger gap %u us", (unsigned)SIDEWIBER_RETRIGGER_US_WHEEL);
    } else if (profile == DEVICE_PROFILE_PRECISION_PRO) {
        /* The discovery packet is captured BEFORE Necroware's readID() trigger
         * exchange. Its length can be 48 samples at cold start, but that does
         * not reliably describe the subsequent steady-state runtime packet.
         * On this hardware the stable post-ID Precision Pro stream is the
         * known-good 16-clock / 3-data-bit format. Always start that reader;
         * do not bind the runtime reader to detection.sample_mode from the
         * pre-ID packet. This preserves the validated 16x3 post-ID path with its
         * 2MHz rising-edge sampling and 20us/3ms PIO timing. */
        (void)sample_mode;
        stream_sample_mode = 3u;
        stream_sample_count = 16u;
        uint offset = pio_add_program(gameport_pio,
                                       &read_precision_3bit_program);
        read_precision_3bit_program_init(gameport_pio, gameport_sm, offset,
                                         2000000u, PIN_TRIGGER, PIN_CLK,
                                         PIN_D0, PIN_D1, PIN_D2);
        pio_sm_put_blocking(gameport_pio, gameport_sm,
                            sw_gap_count(SIDEWIBER_RETRIGGER_US_PP, 2000000u));
        DBG_LOG("EVT Precision Pro retrigger gap %u us",
                (unsigned)SIDEWIBER_RETRIGGER_US_PP);
        pio_sm_set_pins_with_mask(gameport_pio, gameport_sm, 0u,
                                  (1u << PIN_TRIGGER));
        busy_wait_us(3000u);
        stream_dma_init();
    } else {
        /* Each classic GamePad contributes 15 bits: five D0-D2 triplets in
         * the normal 3-bit mode, or fifteen one-bit samples in compatibility
         * mode. Chained controllers are concatenated in daisy-chain order. */
        if (profile == DEVICE_PROFILE_GAMEPAD &&
            ((sample_mode == 3u) || (sample_mode == 1u))) {
            stream_sample_mode = sample_mode;
            stream_sample_count = (uint16_t)(((sample_mode == 3u) ? 5u : 15u) *
                                             gamepad_count);
            uint offset;
            if (sample_mode == 3u) {
                offset = pio_add_program(gameport_pio, &read_gamepad_program);
                read_gamepad_program_init(gameport_pio, gameport_sm, offset,
                                          1000000u, PIN_TRIGGER, PIN_CLK,
                                          PIN_D0, PIN_D1, PIN_D2);
            } else {
                offset = pio_add_program(gameport_pio, &read_gamepad_1bit_program);
                read_gamepad_1bit_program_init(gameport_pio, gameport_sm, offset,
                                               1000000u, PIN_TRIGGER, PIN_CLK,
                                               PIN_D0, PIN_D1, PIN_D2);
            }
            /* PIO's inclusive jmp x-- loop receives total sample_count - 1. */
            pio_sm_put_blocking(gameport_pio, gameport_sm,
                                (uint32_t)(stream_sample_count - 1u));
            /* Second word: retrigger gap loop count (see read_gamepad). */
            pio_sm_put_blocking(gameport_pio, gameport_sm,
                                sw_gap_count(SIDEWIBER_RETRIGGER_US_GAMEPAD, 1000000u));
            DBG_LOG("EVT GamePad retrigger gap %u us",
                    (unsigned)SIDEWIBER_RETRIGGER_US_GAMEPAD);
        } else {
            return false;
        }
        /* Match Necroware's 3ms trigger-low cooldown before each packet
         * reader starts. The pin is already configured as a PIO output. */
        pio_sm_set_pins_with_mask(gameport_pio, gameport_sm, 0u,
                                  (1u << PIN_TRIGGER));
        busy_wait_us(3000u);
        stream_dma_init();
    }

    last_frame_us = time_us_32();
    pio_interrupt_clear(gameport_pio, 0u);
    pio_set_irq0_source_enabled(gameport_pio, pis_interrupt0, true);
    irq_set_exclusive_handler(PIO0_IRQ_0, joystick_read_irq);
    irq_set_enabled(PIO0_IRQ_0, true);
    pio_sm_set_enabled(gameport_pio, gameport_sm, true);
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
    serial_diag_event = 7u; /* selected profile runtime reader active */
#endif

    /* In production AUTO, attach USB only after profile and descriptors are
     * finalized. The early-CDC diagnostic build already attached its CDC-only
     * personality at boot; do not call tud_init() a second time when a profile
     * is eventually discovered, or the serial monitor will disconnect/reset. */
    if (!usb_started) {
        tud_init(0u);
        usb_started = true;
    }
    return true;
}
#endif

/* Necroware's Sidewinder::init() retries an unrecognized first packet after
 * explicitly enabling digital mode. This matters for older SideWinder devices
 * which can initially answer with a short/legacy packet. The sequence is four
 * 20us active-high trigger pulses with the documented delays between them.
 *
 * The discovery PIO state machine is stopped before switching this pin to SIO;
 * the next start_probe_capture() call restores PIO ownership with pio_gpio_init.
 * Interrupts are briefly masked to keep the pulse/delay schedule deterministic,
 * matching Necroware's InterruptStopper around enableDigitalMode(). */
static void enable_sidewinder_digital_mode(void)
{
    static const uint16_t delays_us[] = {150u, 875u, 450u, 150u};
    const uint32_t irq_state = save_and_disable_interrupts();

    pio_sm_set_enabled(gameport_pio, gameport_sm, false);
    gpio_set_function(PIN_TRIGGER, GPIO_FUNC_SIO);
    gpio_put(PIN_TRIGGER, 0u);
    gpio_set_dir(PIN_TRIGGER, GPIO_OUT);
    busy_wait_us(3000u);

    for (size_t i = 0u; i < sizeof(delays_us) / sizeof(delays_us[0]); ++i) {
        gpio_put(PIN_TRIGGER, 1u);
        busy_wait_us(20u);
        gpio_put(PIN_TRIGGER, 0u);
        busy_wait_us(delays_us[i]);
    }

    digital_mode_enable_sent = true;
    if (digital_mode_attempts < 255u)
        ++digital_mode_attempts;
    restore_interrupts(irq_state);
}

static void begin_normal_discovery(void)
{
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
    ++serial_diag_scans;
    serial_diag_event = 1u; /* normal packet capture started */
    serial_diag_last_normal_count = 0u;
    serial_diag_last_id_count = 0u;
    serial_diag_last_sample_count = 0u;
    serial_diag_candidate = DEVICE_PROFILE_UNKNOWN;
    serial_diag_mode = 0u;
    serial_diag_stage = 1u;
#endif
    identification_attempt = 0u;
    normal_sample_count = 0u;
    start_probe_capture(false);
}

static void restart_discovery_later(void)
{
    stop_probe_capture();
    next_probe_start_us = time_us_32() + SW_RETRY_DELAY_US;
}

static void finish_discovery_classification(void);

static void finish_normal_packet(void)
{
    uint16_t count = probe_sample_count;
    memcpy(normal_samples, probe_samples, count);
    normal_sample_count = count;
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
    ++serial_diag_normal_done;
    serial_diag_event = 2u; /* normal packet captured */
    serial_diag_last_normal_count = count;
    serial_diag_last_sample_count = count > 48u ? 48u : count;
    memcpy(serial_diag_last_samples, probe_samples,
           serial_diag_last_sample_count);
    serial_diag_stage = (count < 9u) ? 16u : 2u;
#endif
    stop_probe_capture();

    /* These packet lengths are unambiguous without readID(): five 3-bit
     * triplets are one GamePad; ten triplets are two GamePads (30 data bits);
     * 11/33 samples identify the Wheel. In particular, do not send a two-pad
     * chain into the ID handshake: its normal packet already identifies it,
     * and some chained setups do not complete our ID capture sequence. */
    /* One to four one-bit GamePads (15 samples each, data on D0 only; the mode
     * a GamePad can power up in) are classified directly: they do not answer
     * the ID query, so discovery would loop. Three or four three-bit GamePads
     * (15 or 20 samples) get the ID query first, since its reply also tells a
     * FreeStyle Pro apart, and are accepted on parity if it brings no answer. */
    const bool one_bit_gamepad =
        sidewinder_is_one_bit_gamepad_packet(normal_samples, normal_sample_count);
    bool three_bit_chain =
        sidewinder_is_three_bit_gamepad_chain(normal_samples, normal_sample_count);
    if (three_bit_chain && gamepad_chain_id_tries < SW_GAMEPAD_CHAIN_ID_TRIES) {
        ++gamepad_chain_id_tries;
        three_bit_chain = false; /* take the ID path below */
    }

    if (normal_sample_count == 5u || normal_sample_count == 10u ||
        normal_sample_count == 11u || normal_sample_count == 33u ||
        one_bit_gamepad || three_bit_chain) {
        if (normal_sample_count == 5u || normal_sample_count == 10u ||
            one_bit_gamepad || three_bit_chain) {
            if (normal_sample_count == gamepad_stable_value) {
                if (gamepad_stable_n < 255u)
                    ++gamepad_stable_n;
            } else {
                gamepad_stable_value = normal_sample_count;
                gamepad_stable_n = 1u;
            }
            if (gamepad_stable_n < SW_GAMEPAD_CONFIRM_SCANS &&
                gamepad_confirm_tries++ < SW_GAMEPAD_CONFIRM_GIVE_UP) {
                restart_discovery_later();
                return;
            }
        }
        probe_sample_count = 0u;
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
        diagnostic_id_count = 0u;
#endif
        finish_discovery_classification();
        return;
    }

    /* Run a separate Necroware-style ID query for ambiguous 48-bit devices.
     * Its second-trigger pulse is scheduled by the normal packet's clock
     * position: high at N/2 - 1 and low two rising edges later. PIO then
     * counts through the normal packet before collecting additional ID data.
     * This is deliberately separate from Linux's A0-fall/45us algorithm. */
    if (normal_sample_count >= 9u) {
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
        diagnostic_stage = DIAG_STAGE_NORMAL_PACKET_DONE;
#endif
        identification_attempt = 0u;
        start_probe_capture(true);
    } else {
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
        diagnostic_stage = DIAG_STAGE_NORMAL_TOO_SHORT;
        diagnostic_timeout = (normal_sample_count == 0u);
        diagnostic_candidate = DEVICE_PROFILE_UNKNOWN;
        diagnostic_classified = false;
        diagnostic_validated = false;
        diagnostic_publish_snapshot(normal_samples, normal_sample_count);
#endif
        /* Match Necroware's fallback: while a scan cannot identify a model,
         * send its digital-mode activation sequence and retry discovery. */
        enable_sidewinder_digital_mode();
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
        serial_diag_event = 5u; /* short packet; legacy/digital fallback attempted */
        serial_diag_stage = 16u;
#endif
        restart_discovery_later();
    }
}

static void finish_discovery_classification(void)
{
    sidewinder_detection_t detection;
    bool classified = sidewinder_classify(normal_samples, normal_sample_count,
                                          probe_samples, probe_sample_count,
                                          &detection);
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
    ++serial_diag_classifications;
    serial_diag_event = classified ? 3u : 4u;
    serial_diag_last_normal_count = normal_sample_count;
    serial_diag_last_id_count = probe_sample_count;
    serial_diag_candidate = classified ? (uint8_t)detection.profile : DEVICE_PROFILE_UNKNOWN;
    serial_diag_mode = classified ? detection.sample_mode : 0u;
    serial_diag_stage = classified ? 10u : 11u;
#endif
    stop_probe_capture();

#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
    diagnostic_stage = (normal_sample_count == 5u || normal_sample_count == 10u ||
                        normal_sample_count == 11u || normal_sample_count == 33u ||
                        normal_sample_count == 15u || normal_sample_count == 20u ||
                        normal_sample_count == 30u || normal_sample_count == 45u ||
                        normal_sample_count == 60u) ?
        DIAG_STAGE_NORMAL_PACKET_DONE : DIAG_STAGE_ID_PACKET_DONE;
    diagnostic_classified = classified;
    diagnostic_validated = false;
    diagnostic_candidate = classified ? (uint8_t)detection.profile : DEVICE_PROFILE_UNKNOWN;

    if (!classified) {
        diagnostic_stage = DIAG_STAGE_CLASSIFIER_REJECTED;
    } else if (detection.profile == DEVICE_PROFILE_SIDEWINDER_WHEEL) {
        uint64_t samples = 0u;
        for (uint16_t i = 0u; i < normal_sample_count && i < 11u; ++i)
            samples |= (uint64_t)(normal_samples[i] & 0x07u) << (i * 3u);
        sidewiber_report_t validation = {0};
        /* The current Wheel input PIO/decoder implements the 11-triplet
         * (3-bit) packet. The 33-sample (1-bit) variant is classified but is
         * not enabled until its separate input reader is implemented. */
        diagnostic_validated = (normal_sample_count == 11u &&
                                detection.sample_mode == 3u &&
                                input_device_decode_wheel_samples(samples, &validation));
        diagnostic_stage = diagnostic_validated ? DIAG_STAGE_WHEEL_VALID :
                                                   DIAG_STAGE_CLASSIFIER_REJECTED;
    } else if (detection.profile == DEVICE_PROFILE_SIDEWINDER_FFP) {
        /* Keep the same FFP parity/hat gate as normal AUTO mode, but do not
         * switch profiles or run the hardware handshake in diagnostic mode. */
        diagnostic_validated =
            input_device_validate_ffp_samples(normal_samples, normal_sample_count);
        diagnostic_stage = diagnostic_validated ? DIAG_STAGE_FFP_VALID :
                                                   DIAG_STAGE_CLASSIFIER_REJECTED;
    } else if (detection.profile == DEVICE_PROFILE_PRECISION_PRO) {
        sidewiber_report_t validation = {0};
        diagnostic_validated = input_device_decode_precision_samples(
            normal_samples, normal_sample_count, &validation);
        diagnostic_stage = diagnostic_validated ? DIAG_STAGE_PRECISION_VALID :
                                                   DIAG_STAGE_CLASSIFIER_REJECTED;
    } else if (detection.profile == DEVICE_PROFILE_GAMEPAD) {
        sidewiber_report_t validation_reports[4] = {{0}};
        diagnostic_validated = input_device_decode_gamepad_chain_samples(
            normal_samples, normal_sample_count, detection.sample_mode,
            detection.gamepad_count, validation_reports);
        diagnostic_stage = diagnostic_validated ? DIAG_STAGE_GAMEPAD_VALID :
                                                   DIAG_STAGE_CLASSIFIER_REJECTED;
    } else {
        diagnostic_stage = DIAG_STAGE_OTHER_MODEL;
    }
    diagnostic_publish_snapshot(normal_samples, normal_sample_count);
    restart_discovery_later();
#else
    if (classified && detection.profile == DEVICE_PROFILE_SIDEWINDER_WHEEL) {
        uint64_t samples = 0u;
        for (uint16_t i = 0u; i < normal_sample_count && i < 11u; ++i)
            samples |= (uint64_t)(normal_samples[i] & 0x07u) << (i * 3u);
        sidewiber_report_t validation = {0};
        /* Only the 11-sample / 3-bit Wheel reader is implemented today. */
        if (normal_sample_count == 11u && detection.sample_mode == 3u &&
            input_device_decode_wheel_samples(samples, &validation)) {
            (void)start_selected_device(DEVICE_PROFILE_SIDEWINDER_WHEEL, 3u, 0u);
            return;
        }
    } else if (classified && detection.profile == DEVICE_PROFILE_SIDEWINDER_FFP) {
        /* Keep the established FFP parity/hat gate and input/FFB path. */
        if (input_device_validate_ffp_samples(normal_samples, normal_sample_count)) {
            (void)start_selected_device(DEVICE_PROFILE_SIDEWINDER_FFP, 3u, 0u);
            return;
        }
    } else if (classified && detection.profile == DEVICE_PROFILE_PRECISION_PRO) {
        sidewiber_report_t validation = {0};
        if (input_device_decode_precision_samples(normal_samples,
                                                  normal_sample_count,
                                                  &validation)) {
            /* The pre-ID packet's sample_mode is not the runtime mode: the
             * ID exchange occurs between discovery and the streaming reader.
             * Start Precision Pro in its proven 16x3 post-ID mode. */
            (void)start_selected_device(DEVICE_PROFILE_PRECISION_PRO, 3u, 0u);
            return;
        }
    } else if (classified && detection.profile == DEVICE_PROFILE_GAMEPAD) {
        sidewiber_report_t validation_reports[4] = {{0}};
        /* Each 15-bit slice is checked independently, just as Linux does. */
        const bool gamepad_valid = input_device_decode_gamepad_chain_samples(
            normal_samples, normal_sample_count, detection.sample_mode,
            detection.gamepad_count, validation_reports);
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
        serial_diag_stage = gamepad_valid ? 20u : 11u;
        serial_diag_event = gamepad_valid ? 5u : 6u;
#endif
        if (gamepad_valid) {
            (void)start_selected_device(DEVICE_PROFILE_GAMEPAD, detection.sample_mode,
                                       detection.gamepad_count);
            return;
        }
    }

    /* FreeStyle Pro and ambiguous/invalid packets remain disconnected and
     * are retried safely; valid one-to-four GamePad chains are supported. */
    restart_discovery_later();
#endif
}

static void discovery_task(void)
{
    uint32_t now = time_us_32();

    if (!probe_active) {
        if (deadline_reached(now, next_probe_start_us))
            begin_normal_discovery();
        return;
    }

    /* The PIO follows Necroware's readID() timing without CPU clock IRQs:
     * - IRQ 3: readBits() observed its initial clock-high state;
     * - IRQ 2: second trigger pulse (high at rise, low at rise+2) completed;
     * - IRQ 5: PIO counted through the Nth normal-packet rising edge and has
     *          begun storing the additional identification samples. */
    if (probe_is_identification && !probe_id_clock_started &&
        pio_interrupt_get(gameport_pio, 3u)) {
        pio_interrupt_clear(gameport_pio, 3u);
        probe_id_clock_started = true;
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
        diagnostic_stage = DIAG_STAGE_ID_CLOCK_READY;
#endif
    }

    if (probe_is_identification && !probe_kick_sent &&
        pio_interrupt_get(gameport_pio, 2u)) {
        pio_interrupt_clear(gameport_pio, 2u);
        probe_kick_sent = true;
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
        diagnostic_stage = DIAG_STAGE_SECOND_TRIGGER_SENT;
#endif
    }

    if (probe_is_identification && !probe_id_payload_started &&
        pio_interrupt_get(gameport_pio, 5u)) {
        pio_interrupt_clear(gameport_pio, 5u);
        probe_id_payload_started = true;
        probe_started_us = now;
        probe_last_sample_us = now;
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
        diagnostic_stage = DIAG_STAGE_ID_CAPTURE;
        diagnostic_id_count = 0u;
#endif
    }

    /* Necroware readBits() bounds its initial clock-high wait to 100 fast
     * GPIO reads. Use a 200us guard here to cover that order of magnitude
     * while accounting for the RP2040 PIO launch/pulse overhead. */
    if (probe_is_identification && !probe_id_clock_started &&
        (uint32_t)(now - probe_started_us) >= SW_ID_START_TIMEOUT_US) {
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
        diagnostic_timeout = true;
        diagnostic_stage = DIAG_STAGE_ID_CLOCK_TIMEOUT;
#endif
        restart_discovery_later();
        return;
    }

    drain_probe_fifo();
    now = time_us_32();

    if (probe_sample_count >= SW_MAX_PACKET_SAMPLES ||
        (probe_sample_count != 0u &&
         (uint32_t)(now - probe_last_sample_us) >= SW_PACKET_GAP_US)) {
        if (probe_is_identification)
            finish_discovery_classification();
        else
            finish_normal_packet();
        return;
    }

    if ((uint32_t)(now - probe_started_us) >= SW_CAPTURE_TIMEOUT_US) {
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
        diagnostic_timeout = true;
        if (!probe_is_identification)
            diagnostic_stage = DIAG_STAGE_NORMAL_TIMEOUT;
        else if (!probe_id_clock_started)
            diagnostic_stage = DIAG_STAGE_ID_CLOCK_TIMEOUT;
        else if (!probe_kick_sent)
            diagnostic_stage = DIAG_STAGE_SECOND_TRIGGER_TIMEOUT;
        else if (!probe_id_payload_started)
            diagnostic_stage = DIAG_STAGE_ID_TAIL_TIMEOUT;
        else if (probe_sample_count == 0u)
            diagnostic_stage = DIAG_STAGE_ID_EMPTY_TIMEOUT;
        else
            diagnostic_stage = DIAG_STAGE_ID_CAPTURE_TIMEOUT;
#endif
        if (probe_is_identification && identification_attempt == 0u &&
            probe_id_payload_started && probe_sample_count == 0u) {
            ++identification_attempt;
            start_probe_capture(true);
        } else {
            /* A device that sends no clock at all never reaches
             * finish_normal_packet(), so its digital-mode activation belongs
             * here (Necroware and Linux both send it on "no packet"). */
            if (!probe_is_identification && probe_sample_count == 0u)
                enable_sidewinder_digital_mode();
            restart_discovery_later();
        }
    }
}

static void initialize_common_hardware(void)
{
    uart_init(uart0, 31250u);
    gpio_set_function(PIN_MIDI_TX, UART_FUNCSEL_NUM(uart0, PIN_MIDI_TX));
    ffb_transport_init();
    dbg_init();
    ffb_backend_init();
    input_filter_reset();
}

int main(void)
{
    device_profile_init();
    initialize_common_hardware();
#if defined(SIDEWIBER_WATCHDOG)
    /* Recover from a wedged PIO/IRQ/USB state without a physical replug. Every
     * blocking step in this firmware (FFP handshake ~0.4 s, 3 ms cooldowns) is
     * far below the timeout; the loops below feed it on every pass. */
    watchdog_enable(SIDEWIBER_WATCHDOG_MS, true);
#endif
    next_probe_start_us = time_us_32();
#if defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
    /* Attach the CDC-only monitor before touching the GamePort. The host can
     * connect after boot; scan counters and the latest packet are retained. */
    tud_init(0u);
    usb_started = true;
    serial_diag_event = 0u;
#endif

#if defined(SIDEWIBER_FORCE_PROFILE_FFP)
    (void)start_selected_device(DEVICE_PROFILE_SIDEWINDER_FFP, 3u, 0u);
#elif defined(SIDEWIBER_FORCE_PROFILE_WHEEL)
    (void)start_selected_device(DEVICE_PROFILE_SIDEWINDER_WHEEL, 3u, 0u);
#else
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
    uint offset = pio_add_program(gameport_pio, &sidewinder_probe_diag_program);
#else
    uint offset = pio_add_program(gameport_pio, &sidewinder_probe_program);
#endif
    probe_program_offset = offset;
#if !defined(SIDEWIBER_AUTO_DIAGNOSTIC)
    probe_program_loaded = true;
#endif
    begin_normal_discovery();

#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
    /* Present the input-only diagnostic HID identity. No profile or FFB
     * backend is selected; the probe continues in the main loop. */
    tud_init(0u);
    usb_started = true;
#endif

    while (!usb_started) {
#if defined(SIDEWIBER_WATCHDOG)
        watchdog_update();
#endif
        discovery_task();
        ffb_transport_task();
        tight_loop_contents();
    }
#endif

    while (true) {
#if defined(SIDEWIBER_WATCHDOG)
        watchdog_update();
#endif
        if (usb_started) {
#if !defined(SIDEWIBER_AUTO_DIAGNOSTIC)
            if (device_profile_get() == DEVICE_PROFILE_SIDEWINDER_WHEEL &&
                wheel_valid_frame_seen && !wheel_backend_notified) {
                wheel_valid_frame_seen = false;
                wheel_backend_notified = true;
                ffb_backend_device_ready();
            }
#endif
            tud_task();
            ffb_transport_task();
#if defined(SIDEWIBER_AUTO_DIAGNOSTIC)
            discovery_task();
            hid_task();
#elif defined(SIDEWIBER_AUTO_SERIAL_DIAGNOSTIC)
            /* This build is a CDC-only discovery monitor. Keep scanning until
             * a profile is selected, then continue streaming telemetry. It
             * does not include a Precision Pro runtime watchdog implementation. */
            if (device_profile_get() == DEVICE_PROFILE_UNKNOWN)
                discovery_task();
            serial_diag_task();
#else
            hid_task();
#if defined(SIDEWIBER_RESTART_ON_DISCONNECT)
            connection_task();
#endif
#endif
            ffb_transport_task();
            dbg_task();
        } else {
            discovery_task();
            ffb_transport_task();
            tight_loop_contents();
        }
    }
}
