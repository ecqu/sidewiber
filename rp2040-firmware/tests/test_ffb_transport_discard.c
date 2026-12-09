/* Host test for ffb_transport_discard_pending(): a message that has already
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
static uint8_t tx_log[128];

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

int main(void)
{
    const uint8_t m1[] = {0xc5u, 0x06u};
    const uint8_t m2[] = {0xb5u, 0x20u, 0x03u};
    const uint8_t m3[] = {0xc5u, 0x01u};
    const uint8_t m4[] = {0xc5u, 0x03u};

    /* Case 1: discard while a message is half sent. */
    ffb_transport_init();
    tx_log_len = 0u;
    assert(ffb_transport_enqueue(m1, sizeof m1));
    assert(ffb_transport_enqueue(m2, sizeof m2));
    assert(ffb_transport_enqueue(m3, sizeof m3));
    pump(1);                               /* first byte of m1 leaves */
    assert(tx_log_len == 1u && tx_log[0] == 0xc5u);
    ffb_transport_discard_pending();       /* m2, m3 must vanish; m1 must finish */
    pump(40);
    {   const uint8_t want[] = {0xc5u, 0x06u};
        expect(want, sizeof want); }
    assert(ffb_transport_occupancy() == 0u);

    /* The transport keeps working afterwards. */
    assert(ffb_transport_enqueue(m4, sizeof m4));
    pump(10);
    {   const uint8_t want[] = {0xc5u, 0x06u, 0xc5u, 0x03u};
        expect(want, sizeof want); }

    /* Case 2: discard while idle drops everything queued. */
    ffb_transport_init();
    tx_log_len = 0u;
    assert(ffb_transport_enqueue(m1, sizeof m1));
    assert(ffb_transport_enqueue(m2, sizeof m2));
    assert(ffb_transport_occupancy() == 5u);
    ffb_transport_discard_pending();
    assert(ffb_transport_occupancy() == 0u);
    pump(20);
    assert(tx_log_len == 0u);

    /* Case 3: discard when the in-flight message is a 3-byte B5. */
    ffb_transport_init();
    tx_log_len = 0u;
    assert(ffb_transport_enqueue(m2, sizeof m2));
    assert(ffb_transport_enqueue(m1, sizeof m1));
    pump(2);                               /* B5 20 sent, 03 still pending */
    ffb_transport_discard_pending();
    pump(30);
    {   const uint8_t want[] = {0xb5u, 0x20u, 0x03u};
        expect(want, sizeof want); }

    puts("ffb-transport discard tests: PASS (in-flight message completes, queued messages dropped, transport recovers)");
    return 0;
}
