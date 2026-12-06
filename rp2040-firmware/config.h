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

#endif
