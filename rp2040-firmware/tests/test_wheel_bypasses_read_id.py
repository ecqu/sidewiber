#!/usr/bin/env python3
from pathlib import Path

root = Path(__file__).resolve().parents[1]
main = (root / "main.c").read_text()
detect = (root / "sidewinder_detect.c").read_text()

# The normal-packet completion path must classify Wheel and GamePad packet lengths before
# it can start the separate Necroware readID() transaction.
direct_branch = ("if (normal_sample_count == 5u || normal_sample_count == 10u ||\n"
                 "        normal_sample_count == 11u || normal_sample_count == 33u) {")
assert direct_branch in main
branch_start = main.index(direct_branch)
branch_end = main.index("/* Run a separate Necroware-style ID query", branch_start)
branch = main[branch_start:branch_end]
assert "probe_sample_count = 0u;" in branch
assert "finish_discovery_classification();" in branch
assert "normal_sample_count == 5u" in branch  # 5 triplets = single GamePad
assert "normal_sample_count == 10u" in branch  # 10 triplets = two GamePads; no ID needed
assert "normal_sample_count == 15u" not in branch  # 45-bit three-pad chain/FSP needs readID
assert "normal_sample_count >= 9u" in main

# Classification must work with an empty identification packet for Wheel.
assert "if (normal_count == 11u || normal_count == 33u)" in detect
assert "result->identification_samples = 0u;" in detect

# The current runtime Wheel backend is intentionally gated to the known
# 11-sample/3-bit reader, not the unimplemented 33-sample/1-bit variant.
assert "normal_sample_count == 11u &&" in main
assert "detection.sample_mode == 3u" in main

print("Wheel and unambiguous one/two-GamePad direct identification; 3/4-pad ID routing: PASS")
