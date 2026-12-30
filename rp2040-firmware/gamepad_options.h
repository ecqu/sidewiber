#ifndef SIDEWIBER_GAMEPAD_OPTIONS_H
#define SIDEWIBER_GAMEPAD_OPTIONS_H

/* How the classic GamePad presents itself to the host (set with cmake
 * -DSIDEWIBER_GAMEPAD_DPAD=HAT|AXES and -DSIDEWIBER_GAMEPAD_BUTTON10=SELECT|MODE).
 *
 * D-pad: 1 = Game Pad hat switch (ABS_HAT0X/Y on Linux, a "POV hat" on
 * Windows), which is what gamepad-aware software such as SDL and gilrs treat
 * as the d-pad. 0 = digital X/Y axes (0, centre, 1023), what the kernel's own
 * sidewinder driver reports (ABS_X/ABS_Y); hosts see those as a left stick.
 *
 * Tenth button (report bit 9, the pad's "M" button): 1 = Select
 * (BTN_SELECT), 0 = Mode (BTN_MODE, the kernel driver's choice). The pad has
 * Start and M but no Select; Select is what emulators and games expect next to
 * Start, while BTN_MODE is the "Guide" button that some desktops and launchers
 * intercept. The separate button labelled "Mode" (with the LED) switches the
 * pad between analog and digital mode in hardware and is not in the packet. */
#ifndef SIDEWIBER_GAMEPAD_DPAD_HAT
#define SIDEWIBER_GAMEPAD_DPAD_HAT 1
#endif
#ifndef SIDEWIBER_GAMEPAD_BUTTON10_SELECT
#define SIDEWIBER_GAMEPAD_BUTTON10_SELECT 1
#endif

#endif
