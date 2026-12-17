#ifndef SIDEWIBER_DEBUG_SERIAL_H
#define SIDEWIBER_DEBUG_SERIAL_H
/* Optional debug serial port (SIDEWIBER_DEBUG_SERIAL=ON): a CDC interface next
 * to the normal HID device that logs the MIDI bytes sent to the controller,
 * the USB output reports received from the host, frame statistics and
 * connection events, and accepts a few commands (type `help`). Everything is
 * non-blocking and compiles to nothing when the option is off. */
#include <stddef.h>
#include <stdint.h>

#if defined(SIDEWIBER_DEBUG_SERIAL)

typedef struct {
    uint32_t frames;        /* PIO frame IRQs handled */
    uint32_t reports;       /* HID input reports actually sent to the host */
    uint32_t per_min;       /* packet period stats since the last STAT (us) */
    uint32_t per_max;
    uint32_t per_sum;
    uint32_t per_n;
    uint32_t valid;
    uint32_t invalid;
    uint32_t valid_total;   /* cumulative, all profiles */
    uint32_t invalid_total;
    uint32_t ffp_par_ok;
    uint32_t ffp_par_bad;
    uint32_t last_first;    /* last raw FIFO words (FFP and Wheel) */
    uint32_t last_second;
    uint8_t  last_samples[48];  /* last stream samples (Precision Pro / GamePad) */
    uint8_t  last_sample_count;
    uint8_t  penalty;       /* link-quality penalty */
    uint8_t  ffp_trusted;
} dbg_counters_t;

extern volatile dbg_counters_t dbg_cnt;

void dbg_init(void);
void dbg_task(void);
void dbg_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void dbg_note_frame(uint32_t now_us);
void dbg_report(const char *kind, uint8_t report_id, const uint8_t *data, uint16_t len);

/* Provided by main.c. */
uint32_t sw_debug_frame_age_ms(void);

#define DBG_INC(field)      (dbg_cnt.field++)
#define DBG_FRAME(now_us)   dbg_note_frame(now_us)
#define DBG_SET(field, v)   (dbg_cnt.field = (v))
#define DBG_LOG(...)        dbg_printf(__VA_ARGS__)
#define DBG_SAMPLES(src, n)                                              \
    do {                                                                 \
        uint8_t dbg_n_ = (uint8_t)((n) < 48u ? (n) : 48u);               \
        for (uint8_t dbg_i_ = 0u; dbg_i_ < dbg_n_; ++dbg_i_)             \
            dbg_cnt.last_samples[dbg_i_] = (src)[dbg_i_];                \
        dbg_cnt.last_sample_count = dbg_n_;                              \
    } while (0)

#else

#define dbg_init()                  ((void)0)
#define dbg_task()                  ((void)0)
#define dbg_report(k, id, d, n)     ((void)0)
#define DBG_INC(field)              ((void)0)
#define DBG_FRAME(now_us)           ((void)0)
#define DBG_SET(field, v)           ((void)0)
#define DBG_LOG(...)                ((void)0)
#define DBG_SAMPLES(src, n)         ((void)0)

#endif
#endif
