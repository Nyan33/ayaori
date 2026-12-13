#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Linux host test. The final output sink is replaced, not the plug-in.
set -euo pipefail
worker=$(realpath "${1:?path to the Linux keys host}")
dexed=$(realpath "${2:?path to a trusted Dexed 1.1.1 Linux .vst3}")
want=b03eb5d8a66852f33b7d571e7e8880abbe8c3da2778a33571e0688f951f2f8e6
echo "$want  $dexed/Contents/x86_64-linux/Dexed.so" | sha256sum -c -
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
sh -n launch.sh
python3 -B tests/test_evidence.py
javac -source 8 -target 8 -d "$work" Keybed.java LocalChecks.java Meter.java \
    KeyPipe.java KeyStream.java ../enforcing/WorkerGuard.java tests/*.java
for test in KeyTest LocalChecksTest BridgeTest StreamTest; do
    timeout 90s java -cp "$work" dev.ayaoriqa."$test" "$worker" "$dexed"
done
