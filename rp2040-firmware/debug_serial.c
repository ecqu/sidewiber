#include "debug_serial.h"

#if defined(SIDEWIBER_DEBUG_SERIAL)

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pico/stdlib.h"
#include "hardware/sync.h"
#include "tusb.h"

#include "debug_text.h"
#include "ffb_transport.h"
#include "ffb_wheel_backend.h"
#include "device_profile.h"

volatile dbg_counters_t dbg_cnt;

static dbg_ring_t ring;
static uint8_t ring_storage[8192];
static bool trace_on = true;
static bool stats_on = true;
static uint32_t stats_period_ms = 1000u;
static uint32_t next_stats_ms;
static uint32_t prev_frames, prev_valid, prev_invalid, prev_reports;
static char line[200];
static size_t line_len;

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static void emit_line(const char *text)
{
    char buf[460];
    int n = snprintf(buf, sizeof buf, "[%7lu] %s\r\n", (unsigned long)now_ms(), text);
    if (n > 0)
        (void)dbg_ring_put(&ring, buf, (size_t)(n < (int)sizeof buf ? n : (int)sizeof buf - 1));
}

/* Called from the PIO frame IRQ: time between consecutive packets. Gaps over
 * one second (first packet, reconnect) are not periods and are skipped. */
void dbg_note_frame(uint32_t now_us)
{
    static uint32_t last_us;
    const uint32_t d = (uint32_t)(now_us - last_us);
    last_us = now_us;
    if (d == 0u || d > 1000000u)
        return;
    if (dbg_cnt.per_n == 0u || d < dbg_cnt.per_min)
        dbg_cnt.per_min = d;
    if (d > dbg_cnt.per_max)
        dbg_cnt.per_max = d;
    dbg_cnt.per_sum += d;
    ++dbg_cnt.per_n;
}

void dbg_printf(const char *fmt, ...)
{
    char text[260];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    emit_line(text);
}

static size_t hex_append(char *dst, size_t cap, const uint8_t *d, size_t n)
{
    size_t w = 0u;
    for (size_t i = 0u; i < n && w + 3u < cap; ++i)
        w += (size_t)snprintf(dst + w, cap - w, "%02x ", d[i]);
    if (w) dst[--w] = '\0';
    return w;
}

void dbg_report(const char *kind, uint8_t report_id, const uint8_t *data, uint16_t len)
{
    char text[260];
    size_t w;
    if (!trace_on)
        return;
    w = (size_t)snprintf(text, sizeof text, "%s id=%02x n=%u: ", kind, report_id, (unsigned)len);
    hex_append(text + w, sizeof text - w, data, len > 64u ? 64u : len);
    emit_line(text);
}

/* Called by the transport when a MIDI message starts leaving the UART. */
static void midi_trace(const uint8_t *data, size_t len)
{
    char text[260];
    size_t w;
    if (!trace_on)
        return;
    w = (size_t)snprintf(text, sizeof text, "MIDI n=%u: ", (unsigned)len);
    hex_append(text + w, sizeof text - w, data, len);
    emit_line(text);
}

static const char *profile_name(void)
{
    switch (device_profile_get()) {
    case DEVICE_PROFILE_SIDEWINDER_FFP: return "FFP";
    case DEVICE_PROFILE_SIDEWINDER_WHEEL: return "FFW";
    case DEVICE_PROFILE_PRECISION_PRO: return "PP";
    case DEVICE_PROFILE_GAMEPAD: return "GP";
    default: return "?";
    }
}

static void print_stats(void)
{
    const dbg_counters_t c = dbg_cnt;
    const uint32_t per_s = stats_period_ms ? (1000u / stats_period_ms) : 1u;
    const device_profile_t prof = device_profile_get();
    char text[420];
    char raw[120];
    size_t w;

    /* What the controller is currently sending, in the form that fits it. */
    if (prof == DEVICE_PROFILE_SIDEWINDER_FFP) {
        snprintf(raw, sizeof raw, "ffp[par ok=%lu bad=%lu trusted=%u] raw=%08lx:%08lx",
                 (unsigned long)c.ffp_par_ok, (unsigned long)c.ffp_par_bad,
                 (unsigned)c.ffp_trusted,
                 (unsigned long)c.last_second, (unsigned long)c.last_first);
    } else if (prof == DEVICE_PROFILE_SIDEWINDER_WHEEL) {
        snprintf(raw, sizeof raw, "raw=%08lx:%08lx",
                 (unsigned long)c.last_second, (unsigned long)c.last_first);
    } else {
        /* one digit per 3-bit (or 1-bit) sample */
        char digits[56];
        uint8_t n = c.last_sample_count < 48u ? c.last_sample_count : 48u;
        for (uint8_t i = 0u; i < n; ++i)
            digits[i] = (char)('0' + (c.last_samples[i] & 7u));
        digits[n] = '\0';
        snprintf(raw, sizeof raw, "smp[%u]=%s", (unsigned)n, digits);
    }

    /* Packet period over the last interval; reset so every STAT is fresh. */
    uint32_t per_min, per_max, per_avg;
    {
        const uint32_t irq = save_and_disable_interrupts();
        per_min = dbg_cnt.per_min;
        per_max = dbg_cnt.per_max;
        per_avg = dbg_cnt.per_n ? (dbg_cnt.per_sum / dbg_cnt.per_n) : 0u;
        dbg_cnt.per_min = 0u;
        dbg_cnt.per_max = 0u;
        dbg_cnt.per_sum = 0u;
        dbg_cnt.per_n = 0u;
        restore_interrupts(irq);
    }

    w = (size_t)snprintf(text, sizeof text,
             "STAT prof=%s frames/s=%lu rep/s=%lu period[min/avg/max us]=%lu/%lu/%lu "
             "valid=%lu invalid=%lu total[ok=%lu bad=%lu] "
             "pen=%u age=%lums %s q=%u drop=%lu coal=%lu dbgdrop=%lu",
             profile_name(),
             (unsigned long)((c.frames - prev_frames) * per_s),
             (unsigned long)((c.reports - prev_reports) * per_s),
             (unsigned long)per_min, (unsigned long)per_avg, (unsigned long)per_max,
             (unsigned long)(c.valid - prev_valid),
             (unsigned long)(c.invalid - prev_invalid),
             (unsigned long)c.valid_total, (unsigned long)c.invalid_total,
             (unsigned)c.penalty, (unsigned long)sw_debug_frame_age_ms(), raw,
             (unsigned)ffb_transport_occupancy(), (unsigned long)ffb_transport_dropped(),
             (unsigned long)ffb_transport_coalesced(), (unsigned long)ring.dropped);
    (void)w;
    prev_frames = c.frames; prev_valid = c.valid; prev_invalid = c.invalid;
    prev_reports = c.reports;
    emit_line(text);
}

static void handle_command(char *cmd)
{
    while (*cmd == ' ') ++cmd;
    if (!*cmd)
        return;
    if (strcmp(cmd, "help") == 0) {
        emit_line("commands: help | stat | trace on|off | stats on|off | rate <ms> | tx <hex bytes> | wf1 <id> <addr> <value>");
        emit_line("  wf1 sends one Wheel F1 parameter write with correct checksum (decimal or 0x..).");
        emit_line("  MIDI/OUT lines show what is sent to the controller and received from the host.");
        emit_line("  tx injects raw bytes into the MIDI queue (e.g. tx f3 6a). Debug only.");
    } else if (strcmp(cmd, "stat") == 0) {
        print_stats();
    } else if (strncmp(cmd, "trace ", 6) == 0) {
        trace_on = (strcmp(cmd + 6, "on") == 0);
        emit_line(trace_on ? "trace on" : "trace off");
    } else if (strncmp(cmd, "stats ", 6) == 0) {
        stats_on = (strcmp(cmd + 6, "on") == 0);
        emit_line(stats_on ? "stats on" : "stats off");
    } else if (strncmp(cmd, "rate ", 5) == 0) {
        long v = strtol(cmd + 5, NULL, 10);
        if (v >= 100 && v <= 60000) {
            stats_period_ms = (uint32_t)v;
            emit_line("rate set");
        } else {
            emit_line("rate must be 100..60000 ms");
        }
    } else if (strncmp(cmd, "wf1 ", 4) == 0) {
        char *end = NULL;
        long id = strtol(cmd + 4, &end, 0);
        long addr = strtol(end, &end, 0);
        long val = strtol(end, &end, 0);
        if (device_profile_get() != DEVICE_PROFILE_SIDEWINDER_WHEEL) {
            emit_line("wf1: only for the Wheel personality");
        } else if (id < 1 || id > 40 || addr < 0 || addr > 0x3f || val < 0 || val > 0x3fff) {
            emit_line("usage: wf1 <effect id 1..40> <address 0..63> <value 0..16383>");
        } else if (ffb_wheel_backend_debug_f1((uint8_t)id, (uint8_t)addr, (uint16_t)val)) {
            dbg_printf("wf1 id=%ld addr=%ld value=%ld queued", id, addr, val);
        } else {
            emit_line("wf1: queue full");
        }
    } else if (strncmp(cmd, "tx ", 3) == 0) {
        uint8_t bytes[64];
        int n = dbg_parse_hex(cmd + 3, bytes, sizeof bytes);
        if (n <= 0) {
            emit_line("tx: bad hex");
        } else if (ffb_transport_enqueue(bytes, (size_t)n)) {
            dbg_printf("tx queued %d bytes", n);
        } else {
            emit_line("tx: queue full");
        }
    } else {
        emit_line("unknown command (try help)");
    }
}

static void rx_task(void)
{
    while (tud_cdc_available()) {
        int c = tud_cdc_read_char();
        if (c < 0)
            break;
        if (c == '\r' || c == '\n') {
            line[line_len] = '\0';
            if (line_len)
                handle_command(line);
            line_len = 0u;
        } else if (line_len + 1u < sizeof line) {
            line[line_len++] = (char)c;
        }
    }
}

static void tx_task(void)
{
    uint8_t chunk[64];
    uint32_t avail;
    uint16_t n;
    if (!tud_cdc_connected()) {
        /* No terminal open: do not accumulate stale history. */
        dbg_ring_clear(&ring);
        return;
    }
    avail = tud_cdc_write_available();
    if (avail == 0u)
        return;
    n = dbg_ring_peek(&ring, chunk, (uint16_t)(avail < sizeof chunk ? avail : sizeof chunk));
    if (n) {
        uint32_t w = tud_cdc_write(chunk, n);
        dbg_ring_consume(&ring, (uint16_t)w);
        tud_cdc_write_flush();
    }
}

void dbg_init(void)
{
    dbg_ring_init(&ring, ring_storage, (uint16_t)sizeof ring_storage);
    ffb_transport_set_trace(midi_trace);
    next_stats_ms = now_ms() + stats_period_ms;
}

void dbg_task(void)
{
    uint32_t t = now_ms();
    rx_task();
    if (stats_on && (int32_t)(t - next_stats_ms) >= 0) {
        next_stats_ms = t + stats_period_ms;
        if (tud_cdc_connected())
            print_stats();
    }
    tx_task();
}

#endif
