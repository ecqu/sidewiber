#ifndef FFB_TRANSPORT_H
#define FFB_TRANSPORT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void ffb_transport_init(void);
bool ffb_transport_enqueue(const uint8_t *data, size_t len);
void ffb_transport_task(void);
uint16_t ffb_transport_occupancy(void);
uint32_t ffb_transport_dropped(void);
/* Drop every queued message that has not started transmitting. A message that
 * is already partway out of the UART is allowed to finish so the controller
 * never sees a truncated SysEx. Used when the host disappears. */
void ffb_transport_discard_pending(void);

/* Latest-value-wins parameter updates.
 *
 * Games can stream constant-force/period/offset updates far faster than the
 * 31250-baud link can carry them, which used to build up to a second of
 * stale backlog. A message queued with this call replaces an older, still
 * unsent message that has the same `key` and length, in place, so the queue
 * holds at most one pending update per (effect, parameter).
 *
 * Ordering is preserved: every plain ffb_transport_enqueue() call (effect
 * define, start, stop, free, reset, ...) is a barrier, and updates are never
 * merged across a barrier. A message that has begun transmitting is never
 * modified. Use for fixed-length parameter-modify messages only. */
bool ffb_transport_enqueue_coalesced(const uint8_t *data, size_t len, uint32_t key);
/* Milliseconds since boot, for backends that need to age effects. */
uint32_t ffb_transport_now_ms(void);
/* Number of parameter updates merged into an earlier queued message. */
uint32_t ffb_transport_coalesced(void);
/* Optional trace hook, called (from the main loop) with the bytes of each
 * message as it starts leaving the UART. NULL disables. */
typedef void (*ffb_transport_trace_fn)(const uint8_t *data, size_t len);
void ffb_transport_set_trace(ffb_transport_trace_fn fn);

#endif
