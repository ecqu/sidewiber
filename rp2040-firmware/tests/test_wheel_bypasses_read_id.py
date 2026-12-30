#!/usr/bin/env python3
from pathlib import Path

root = Path(__file__).resolve().parents[1]
main = (root / "main.c").read_text()
detect = (root / "sidewinder_detect.c").read_text()

# The normal-packet completion path must classify Wheel and GamePad packet lengths before
# it can start the separate Necroware readID() transaction.
direct_branch = ("if (normal_sample_count == 5u || normal_sample_count == 10u ||\n"
                 "        normal_sample_count == 11u || normal_sample_count == 33u ||\n"
                 "        one_bit_gamepad || three_bit_chain) {")
assert direct_branch in main
branch_start = main.index(direct_branch)
branch_end = main.index("/* Run a separate Necroware-style ID query", branch_start)
branch = main[branch_start:branch_end]
assert "probe_sample_count = 0u;" in branch
assert "finish_discovery_classification();" in branch
assert "normal_sample_count == 5u" in branch  # 5 triplets = single GamePad
assert "normal_sample_count == 10u" in branch  # 10 triplets = two GamePads; no ID needed
assert "normal_sample_count >= 9u" in main

# One-bit GamePads (1-4 pads) skip readID; three/four-pad three-bit chains get
# a few ID queries first and are then accepted on per-pad parity.
guard = main[main.index("const bool one_bit_gamepad ="):main.index(direct_branch)]
assert "sidewinder_is_one_bit_gamepad_packet(normal_samples, normal_sample_count)" in guard
assert "sidewinder_is_three_bit_gamepad_chain(normal_samples, normal_sample_count)" in guard
assert "gamepad_chain_id_tries < SW_GAMEPAD_CHAIN_ID_TRIES" in guard
helper = detect[detect.index("bool sidewinder_is_one_bit_gamepad_packet"):detect.index("bool sidewinder_classify")]
assert "count != 45u && count != 60u" in helper
assert "constant" in helper and "follows_d0" in helper

# Classification must work with an empty identification packet for Wheel.
assert "if (normal_count == 11u || normal_count == 33u)" in detect
assert "result->identification_samples = 0u;" in detect

# The current runtime Wheel backend is intentionally gated to the known
# 11-sample/3-bit reader, not the unimplemented 33-sample/1-bit variant.
assert "normal_sample_count == 11u &&" in main
assert "detection.sample_mode == 3u" in main

print("Wheel and unambiguous one/two-GamePad (3-bit and one-bit) direct identification; 1-4 pad chain routing: PASS")
