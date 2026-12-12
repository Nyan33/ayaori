#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
cd control
name="../evidence/$1"
grep -F 'processor: Note Expression Synth class=' "$name.log"
grep -F 'process calls=657 events=8 samples/channel=168000' "$name.log"
grep -F 'process calls=657 events=0 samples/channel=168000' "$name.log"
cmp silent.wav "$name-silent.wav"
cmp "$name-replay.wav" "$name-repeat.wav"
python3 verify.py "$name-replay.wav" | tee "$name-result.txt"
sha256sum control.wav "$name-"*.wav | tee -a "$name-result.txt"
cmp control.wav "$name-replay.wav"
