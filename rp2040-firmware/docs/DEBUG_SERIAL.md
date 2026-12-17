# Debug serial port (`SIDEWIBER_DEBUG_SERIAL=ON`)

A debug build adds a USB serial port (CDC) next to the normal HID device for the
Force Feedback Pro, Force Feedback Wheel and Precision Pro personalities (the
GamePad personalities are unchanged). The normal build has no serial port and
none of this code. Output is non-blocking and is dropped, never waited for, if
the terminal is slow or closed; nothing is stored while no terminal is open.

Build (separate directory, see BUILD.md):

```fish
cmake -S . -B build-<version>-debug <same options as the normal build> -DSIDEWIBER_DEBUG_SERIAL=ON
```

Connect once the device has enumerated, for example `picocom -b 115200 /dev/ttyACM0`
(the baud rate is ignored). Type `help`.

## Output

Every line starts with the uptime in ms.

| Line | Meaning |
| --- | --- |
| `MIDI n=<len>: xx xx ...` | A message to the controller, printed as it starts leaving the UART. This is exactly what the wheel/stick receives. |
| `OUT id=<hex> n=<len>: ...` | A HID output report from the host (the effect data Linux sends), before any translation. |
| `FEAT id=<hex> n=<len>: ...` | A HID feature report from the host (Create New Effect, ...). |
| `STAT prof=<FFP/FFW/PP/GP> frames/s=.. rep/s=.. period[min/avg/max us]=a/b/c valid=.. invalid=.. total[ok=.. bad=..] pen=.. age=..ms <raw> q=.. drop=.. coal=..` | Once a second. `frames/s` input frames handled (the real GamePort poll rate); `rep/s` HID reports actually sent to the host; `period[...]` shortest/average/longest time between packets over the last interval, in microseconds (it should be about `SIDEWIBER_RETRIGGER_US` plus the packet time; if it stays well above that, something else is the limit); `valid`/`invalid` this period and `total[...]` since boot; `pen` link-quality penalty (restart logic); `age` ms since the last good frame; `q` MIDI bytes queued; `drop` queue overflows; `coal` parameter updates merged. `<raw>` is what the controller last sent: for the FFP `ffp[par ok=.. bad=.. trusted=..] raw=<hi>:<lo>` (parity counts and the last two FIFO words), for the Wheel `raw=<hi>:<lo>`, for the Precision Pro and GamePad `smp[n]=<digits>` (one digit per sample). |
| `EVT ...` | Events: USB mount/unmount/suspend, input going stale or fresh, restart on disconnect. |

## Commands

| Command | Effect |
| --- | --- |
| `help` | List commands |
| `stat` | Print a STAT line now |
| `trace on` / `trace off` | Show/hide MIDI, OUT and FEAT lines |
| `stats on` / `stats off` | Show/hide the periodic STAT line |
| `rate <ms>` | STAT period, 100..60000 |
| `wf1 <id> <addr> <value>` | Wheel only: send one F1 parameter write (effect id, address 0..63, value 0..16383, decimal or `0x`) with the correct checksum and flag byte. Takes effect on a running effect. |
| `tx <hex bytes>` | Inject raw bytes into the MIDI queue, e.g. `tx f3 6a` (Wheel Stop All). Debug only: the firmware's effect tracking does not know about injected messages. |

## Useful captures

**Wheel force growing while an effect plays.** Connect, then in the Linux tester
play a sine effect for a few seconds and stop it. Save the whole log. The `OUT`
lines show what Linux asked for, the `MIDI` lines what was sent to the wheel
(`f0` define, `f1` parameter changes, `f2` start/stop, `f3` stop all). Repeat
with a different duration, with and without autocenter, and note which cases
grow.

**FFP staying enumerated after the GamePort is unplugged.** Leave the log
running, pull the cable, wait ten seconds, and save it. The `STAT` lines before
and after show the frame rate, the parity counters and the raw FIFO words of
whatever the port reads when nothing is connected.


## Wheel envelope experiments (`wf1`)

The Wheel's F0 effect definition contains envelope fields (attack level/time,
fade time/level) whose defaults may make an effect grow in force. F1 addresses
number the F0 body fields in order (a 14-bit time takes one slot). Known:
duration 0, amplitude 7, period 10, offset 11 (periodic) and magnitude 6
(constant). By that numbering the envelope slots are, for a periodic effect,
attack level 5, attack time 6, fade time 8, fade level 9 (these four are
inferred, not verified).

Play a sine in the tester, read the effect id from the `MIDI f2 xx <id>`
(start) line, and while it is growing try, one at a time:

```text
wf1 2 8 0      fade time -> 0
wf1 2 9 17     fade level -> the effect's amplitude (17 for the default sine)
wf1 2 5 17     attack level -> the amplitude
wf1 2 6 0      attack time -> 0
wf1 2 7 100    amplitude -> larger, to confirm F1 changes act on a running effect
```

Note which command (if any) changes how the force behaves, and send the log.
