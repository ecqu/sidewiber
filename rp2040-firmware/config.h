#ifndef CONFIG_H
#define CONFIG_H

/* RP2040 GamePort signal assignments for the supported interface. */
#define PIN_MIDI_TX 0
#define PIN_TRIGGER 2
#define PIN_CLK     3
#define PIN_D0      4
#define PIN_D1      5
#define PIN_D2      6

/* Keep the SideWinder native auto-center disabled for the FFB Pro path. */
//#define DISABLE_AUTO_CENTER

/* IMPORTANT: EXAMPLE_EFFECTS is intentionally NOT enabled.
 * The old trigger kick caused a stale effect-ID collision after Device Reset.
 */

/* Uncomment only if the shifted-button mode is wanted. */
/* #define FIRMWARE_SHIFT */

/* Minimum time, in microseconds, between the final clock edge of a GamePort
 * packet and the next trigger pulse. This is the main limit on the poll rate.
 * 0.5.6 idled 2.1 ms (FFP/Wheel), 3.0 ms (Precision Pro) and 3.1 ms (GamePad)
 * here, which capped polling at roughly 300-480 Hz.
 *
 * Measured on real hardware with 0.5.7 test builds (gap -> result):
 *   FFB Pro   : 350 us works,  250 us enumeration loop   (period = gap + ~55 us)
 *   FFB Wheel : 350 us works,  250 us enumeration loop   (period = gap + ~10 us)
 *   GamePad   : 250 us works (1 pad and 2-pad chain); lower not tried
 *   Prec. Pro : 350, 500, 700 and 1000 us enumeration loop; 1200 us runs
 *               without invalid frames but feels jittery, 1300 us is the lowest
 *               usable value, 1500 us is smooth. Its packet takes ~300 us, so
 *               the poll period is gap + 300 us. 0.5.6 used 3000 us.
 * USB reports are capped at 1000 per second whatever the poll rate, so a gap
 * that polls at 1 kHz or more is enough. The defaults keep roughly 2x margin
 * over the measured limits (FFP, Wheel, GamePad: about 1300 polls/s); the
 * Precision Pro default stays at the 0.5.6 value of 3000 us (about 300 Hz) until
 * its behaviour below 1500 us has been investigated; 1700 us polls at about 500 Hz.
 *
 * Each device has its own define, set with cmake -DSIDEWIBER_RETRIGGER_US_FFP=<us>
 * (also _WHEEL, _GAMEPAD, _PP). The global SIDEWIBER_RETRIGGER_US, when given,
 * is used for every device that has no value of its own. The PIO handoff has
 * a resolution of 9 PIO cycles (9 us at 1 MHz, 4.5 us for Precision Pro). */
#ifndef SIDEWIBER_RETRIGGER_US_FFP
#ifdef SIDEWIBER_RETRIGGER_US
#define SIDEWIBER_RETRIGGER_US_FFP SIDEWIBER_RETRIGGER_US
#else
#define SIDEWIBER_RETRIGGER_US_FFP 700u
#endif
#endif
#ifndef SIDEWIBER_RETRIGGER_US_WHEEL
#ifdef SIDEWIBER_RETRIGGER_US
#define SIDEWIBER_RETRIGGER_US_WHEEL SIDEWIBER_RETRIGGER_US
#else
#define SIDEWIBER_RETRIGGER_US_WHEEL 700u
#endif
#endif
#ifndef SIDEWIBER_RETRIGGER_US_GAMEPAD
#ifdef SIDEWIBER_RETRIGGER_US
#define SIDEWIBER_RETRIGGER_US_GAMEPAD SIDEWIBER_RETRIGGER_US
#else
#define SIDEWIBER_RETRIGGER_US_GAMEPAD 700u
#endif
#endif
#ifndef SIDEWIBER_RETRIGGER_US_PP
#ifdef SIDEWIBER_RETRIGGER_US
#define SIDEWIBER_RETRIGGER_US_PP SIDEWIBER_RETRIGGER_US
#else
#define SIDEWIBER_RETRIGGER_US_PP 3000u
#endif
#endif

#endif
