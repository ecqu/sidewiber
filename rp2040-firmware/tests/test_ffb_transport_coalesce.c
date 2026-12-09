/* Host test for ffb_transport_enqueue_coalesced(): a message that has already
 * started leaving the UART must complete (never a truncated SysEx/PC), while
 * everything still queued behind it is dropped. Uses the real ffb_transport.c
 * against a stubbed UART. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ffb_transport.h"
#include "hardware/uart.h"

static uart_hw_t fake_uart;
stub_uart_inst_t *const uart0 = (stub_uart_inst_t *)&fake_uart;
static uint32_t now_us;
static unsigned calls, max_calls; /* uart_get_hw() calls allowed this step */
static unsigned tx_log_len;
static uint8_t tx_log[4096];

uint32_t time_us_32(void) { return now_us; }

/* ffb_transport.c calls uart_get_hw() once to test TXFF and once more for the
 * DR write of every byte, so allowing two calls lets exactly one byte out. */
uart_hw_t *uart_get_hw(stub_uart_inst_t *u)
{
    (void)u;
    fake_uart.fr = 0x80u;                       /* TX empty, not busy */
    if (calls >= max_calls)
        fake_uart.fr |= 0x20u;                  /* TX FIFO full */
    ++calls;
    return &fake_uart;
}

/* Drive the transport one byte at a time and record what reaches the wire. */
static void pump(unsigned bytes)
{
    for (unsigned i = 0u; i < bytes; ++i) {
        fake_uart.dr = 0xeeeeeeeeu;             /* sentinel */
        calls = 0u;
        max_calls = 2u;
        ffb_transport_task();
        if (fake_uart.dr != 0xeeeeeeeeu && tx_log_len < sizeof tx_log)
            tx_log[tx_log_len++] = (uint8_t)fake_uart.dr;
        now_us += 2000u;                        /* let pacing gaps elapse */
    }
}

static void expect(const uint8_t *want, unsigned n)
{
    if (tx_log_len != n || memcmp(tx_log, want, n) != 0) {
        printf("FAIL: wire bytes (%u):", tx_log_len);
        for (unsigned i = 0u; i < tx_log_len; ++i) printf(" %02x", tx_log[i]);
        printf("\n");
        assert(0);
    }
}

static void clear_log(void) { tx_log_len = 0u; }

/* FFP-style 6-byte parameter message: B5 param id A5 lo hi */
static void put(uint8_t param, uint8_t id, uint8_t lo, int coalesced)
{
    const uint8_t m[6] = {0xb5u, param, id, 0xa5u, lo, 0u};
    uint32_t key = ((uint32_t)0xb5u << 16) | ((uint32_t)param << 8) | id;
    assert(coalesced ? ffb_transport_enqueue_coalesced(m, 6u, key)
                     : ffb_transport_enqueue(m, 6u));
}

int main(void)
{
    /* A: same key twice -> one message carrying the newest value, in the
     * position of the first; a different key keeps its place. */
    ffb_transport_init(); clear_log();
    put(0x40u, 2u, 0x11u, 1);
    put(0x44u, 2u, 0x22u, 1);
    put(0x40u, 2u, 0x33u, 1);
    assert(ffb_transport_occupancy() == 12u);
    pump(40);
    {   const uint8_t want[] = {0xb5u,0x40u,2u,0xa5u,0x33u,0u, 0xb5u,0x44u,2u,0xa5u,0x22u,0u};
        expect(want, sizeof want); }

    /* B: a plain message is a barrier - nothing merges across it. */
    ffb_transport_init(); clear_log();
    put(0x40u, 2u, 0x11u, 1);
    {   const uint8_t start[3] = {0xb5u, 0x20u, 2u}; assert(ffb_transport_enqueue(start, 3u)); }
    put(0x40u, 2u, 0x33u, 1);
    assert(ffb_transport_occupancy() == 15u);
    pump(60);
    {   const uint8_t want[] = {0xb5u,0x40u,2u,0xa5u,0x11u,0u, 0xb5u,0x20u,2u,
                                0xb5u,0x40u,2u,0xa5u,0x33u,0u};
        expect(want, sizeof want); }

    /* C: a message already leaving the UART is never rewritten. */
    ffb_transport_init(); clear_log();
    put(0x40u, 2u, 0x11u, 1);
    pump(2);                              /* B5 40 are on the wire */
    put(0x40u, 2u, 0x33u, 1);             /* must be appended, not merged */
    pump(60);
    {   const uint8_t want[] = {0xb5u,0x40u,2u,0xa5u,0x11u,0u, 0xb5u,0x40u,2u,0xa5u,0x33u,0u};
        expect(want, sizeof want); }

    /* D: a flood of updates to one target stays one message. */
    ffb_transport_init(); clear_log();
    for (unsigned i = 0u; i < 20000u; ++i) put(0x40u, 5u, (uint8_t)(i & 0x7fu), 1);
    assert(ffb_transport_occupancy() == 6u);
    pump(20);
    assert(tx_log_len == 6u && tx_log[4] == (uint8_t)(19999u & 0x7fu));

    /* E: more distinct targets than slots still sends every latest value. */
    ffb_transport_init(); clear_log();
    for (unsigned id = 0u; id < 40u; ++id) put(0x40u, (uint8_t)id, 1u, 1);
    for (unsigned id = 0u; id < 40u; ++id) put(0x40u, (uint8_t)id, 9u, 1);
    pump(1200u);
    assert(tx_log_len >= 40u * 6u);
    for (unsigned m = 0u; m < 40u; ++m) {
        /* every target's last message on the wire carries the newest value */
        unsigned last = 0u;
        for (unsigned i = 0u; i + 6u <= tx_log_len; i += 6u)
            if (tx_log[i + 2u] == m) last = tx_log[i + 4u];
        assert(last == 9u);
    }

    /* F: discard clears coalescing state (no stale positions). */
    ffb_transport_init(); clear_log();
    put(0x40u, 2u, 0x11u, 1);
    ffb_transport_discard_pending();
    put(0x40u, 2u, 0x44u, 1);
    pump(20);
    {   const uint8_t want[] = {0xb5u,0x40u,2u,0xa5u,0x44u,0u};
        expect(want, sizeof want); }

    puts("ffb-transport coalescing tests: PASS (latest-value-wins, barriers, in-flight safety, bounded queue)");
    return 0;
}
