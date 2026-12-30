#!/usr/bin/env python3
from pathlib import Path

root = Path(__file__).resolve().parents[1]
main = (root / "main.c").read_text()
pio = (root / "vendor/read_extra_controllers.pio").read_text()
cmake = (root / "CMakeLists.txt").read_text()
precision_desc = (root / "usb_profile_descriptors_precision.c").read_text()
gamepad_desc = (root / "usb_profile_descriptors_gamepad.c").read_text()
usb = (root / "usb_descriptors.c").read_text()
backend = (root / "ffb_backend.c").read_text()

# Four dedicated runtime readers, one 32-bit FIFO word per clock sample.
for name, count in (("read_precision_3bit", "set x, 15"),
                    ("read_precision_1bit", "set x, 31"),
                    ("read_gamepad", "in pins, 3"),
                    ("read_gamepad_1bit", "in pins, 1")):
    assert f".program {name}" in pio
    assert count in pio
assert pio.count("push block") == 5  # PP 3-bit: one; PP 1-bit: two; each GamePad mode: one
assert pio.count("mov isr, null") == 5
code_only = "\n".join(l.split(";", 1)[0] for l in pio.splitlines())
assert code_only.count("irq nowait 0") == 4   # packet IRQ is raised at the final edge
assert code_only.count("wait 0 irq 0") == 4   # next trigger waits for the CPU/DMA to finish
assert "irq wait 0" not in code_only
assert "nop [31]" not in code_only            # the fixed 3 ms cooldown is gone
# Each separately loaded PIO program must fit the RP2040's 32-instruction RAM.
program_counts = {}
current = None
for line in pio.splitlines():
    if line.startswith(".program "):
        current = line.split()[1]
        program_counts[current] = 0
        continue
    if line.startswith("% c-sdk"):
        current = None
        continue
    if current is None:
        continue
    code = line.split(";", 1)[0].strip()
    if code and not code.startswith(".") and not code.endswith(":"):
        program_counts[current] += 1
assert set(program_counts) == {"read_precision_3bit", "read_precision_1bit", "read_gamepad", "read_gamepad_1bit"}
assert all(count <= 32 for count in program_counts.values()), program_counts
assert "precision3_packet:" in pio and "precision1_packet:" in pio
assert pio.count("set pins, 1 [31]") == 2
# Each reader has one 20us-pulse `nop [7]` (PP only) plus one gap-loop `nop [7]`.
assert code_only.count("nop [7]") == 6
assert "set pins, 0" in pio
# The retrigger gap is a configurable loop: its count is handed over once and
# kept in the OSR (`mov x, osr` restarts the loop for every packet).
for gap in ("precision3_gap", "precision1_gap", "gamepad_gap", "gamepad1_gap"):
    assert f"{gap}:\n    nop [7]\n    jmp x-- {gap}\n    wait 0 irq 0" in pio, gap
assert code_only.count("mov x, osr") == 4
assert code_only.count("pull block") == 6   # PP: one each; GamePad: count then gap word
assert "set y, 1" not in pio and "set x, 30" not in pio
assert abs((40 / 2000000.0) - 0.000020) < 1e-12  # 20us PP trigger pulse
assert 'pico_set_program_version(sidewiber "0.5.8")' in cmake
assert "sm_config_set_in_shift(&c, true, false, 32)" in pio
assert "sm_config_set_fifo_join(&c, fifo_join)" in pio
assert "read_precision_3bit_program_get_default_config(offset),\n                                       PIO_FIFO_JOIN_NONE" in pio
assert "read_precision_1bit_program_get_default_config(offset),\n                                       PIO_FIFO_JOIN_NONE" in pio
assert "PIO_FIFO_JOIN_RX" not in pio  # TX carries the one-time gap word
assert "read_gamepad_program_get_default_config(offset),\n                                       PIO_FIFO_JOIN_NONE" in pio
assert "read_gamepad_1bit_program_get_default_config(offset),\n                                       PIO_FIFO_JOIN_NONE" in pio

# Main configures DMA before starting a streaming PIO reader, waits for each
# complete packet, decodes it, re-arms DMA and only then clears PIO IRQ 0.
assert '#include "hardware/dma.h"' in main
assert "dma_claim_unused_channel(true)" in main
assert "pio_get_dreq(gameport_pio, gameport_sm, false)" in main
# The IRQ must never spin unbounded on DMA: a bounded wait with abort/re-arm
# replaces dma_channel_wait_for_finish_blocking().
assert "dma_channel_wait_for_finish_blocking" not in main
assert "stream_dma_wait_bounded()" in main
assert "dma_channel_abort((uint)stream_dma_channel)" in main
assert "input_device_decode_precision_samples" in main
assert "input_device_decode_gamepad_chain_samples" in main
assert "stream_dma_start();\n        pio_interrupt_clear(gameport_pio, 0u);" in main

# Discovery may identify PP from either pre-ID packet length, but runtime
# always uses the proven 16x3 rising-edge DMA reader after the ID exchange.
# The FFB Pro's known-good fixed reader remains separate.
normalized_main = " ".join(main.split())
assert "profile == DEVICE_PROFILE_PRECISION_PRO" in main
assert "&read_precision_3bit_program" in main
assert "&read_precision_1bit_program" not in main
assert "stream_sample_mode = 3u" in main
assert "stream_sample_count = 16u" in main
assert "start_selected_device(DEVICE_PROFILE_PRECISION_PRO, 3u, 0u)" in normalized_main
assert "profile == DEVICE_PROFILE_GAMEPAD || profile == DEVICE_PROFILE_PRECISION_PRO" in normalized_main
assert "pio_add_program(gameport_pio, &read_joystick_program)" in main
assert "DIAG_STAGE_PRECISION_VALID = 19" in main
assert "DIAG_STAGE_GAMEPAD_VALID = 20" in main
assert "normal_sample_count == 5u" in main  # 5 triplets = 15-bit GamePad
assert "detection.gamepad_count" in main
assert "gamepad_count < 1u || gamepad_count > 4u" in main
assert "stream_sample_count - 1u" in main
assert "stream_sample_words[64]" in main and "stream_sample_bytes[64]" in main
assert "device_profile_get_gamepad_count()" in main
assert "tud_hid_n_report(pad" in main

# Input-only USB personalities must not advertise PID/FFB reports.
for desc, macro in ((precision_desc, "SIDEWINDER_REPORT_DESC_INPUT_JOYSTICK"),
                    (gamepad_desc, "SIDEWINDER_REPORT_DESC_INPUT_GAMEPAD")):
    assert macro in desc
    assert "OUTPUT_SET_EFFECT" not in desc
    assert "FEATURE_CREATE_NEW_EFFECT" not in desc
assert "#define SIDEWIBER_INPUT_PROFILE_GAMEPAD 1" in gamepad_desc
assert "SIDEWIBER_USB_PID_PRECISION" in usb
assert "SIDEWIBER_USB_PID_GAMEPAD" in usb
assert "DEVICE_PROFILE_PRECISION_PRO" in backend
assert "DEVICE_PROFILE_GAMEPAD" in backend

assert "read_extra_controllers.pio" in cmake
assert "hardware_dma" in cmake
# The fixed PP 16x3 runtime reader matches the 2MHz production AUTO probe;
# GamePad stays on its independently timed 1MHz reader.
assert "read_precision_3bit_program_init(gameport_pio, gameport_sm, offset, 2000000u" in normalized_main
assert "read_gamepad_program_init(gameport_pio, gameport_sm, offset, 1000000u" in normalized_main
assert "read_gamepad_1bit_program_init(gameport_pio, gameport_sm, offset, 1000000u" in normalized_main


# Every scan that cannot identify a device, including one with no samples at all,
# gets the digital-mode activation sequence before discovery retries.
assert "static void enable_sidewinder_digital_mode(void)" in main
assert "enable_sidewinder_digital_mode_once" not in main
assert "static const uint16_t delays_us[] = {150u, 875u, 450u, 150u}" in main
assert "busy_wait_us(20u)" in main and "busy_wait_us(3000u)" in main
assert "if (!probe_is_identification && probe_sample_count == 0u)\n                enable_sidewinder_digital_mode();" in main
assert main.count("enable_sidewinder_digital_mode();") == 2
assert "if (!digital_mode_enable_sent)" not in main
# One-bit GamePads are classified without the ID query, after repeated scans.
assert "sidewinder_is_one_bit_gamepad_packet(normal_samples, normal_sample_count);" in main
assert "#define SW_GAMEPAD_CONFIRM_SCANS 3u" in main
assert "flags |= (1u << 10)" in main

print("Precision Pro and GamePad 1/3-bit chain PIO, DMA, multi-HID USB personality, PP fixed 16x3 post-ID reader and legacy-mode fallback checks: PASS", program_counts)
