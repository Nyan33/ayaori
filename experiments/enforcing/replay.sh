#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
mkdir -p evidence
check_user() {
    test "$(adb shell getenforce | tr -d '\r')" = Enforcing
    test "$(adb shell getprop ro.product.cpu.abi | tr -d '\r')" = arm64-v8a
    test "$(adb shell id -u | tr -d '\r')" = 2000
}
check_user
adb install test.apk
adb shell dumpsys package dev.ayaoriqa | grep -E 'userId=|targetSdk=|versionCode=' | tee evidence/package.log
grep -F 'targetSdk=35' evidence/package.log
adb shell am start -W -n dev.ayaoriqa/.Proof
for _ in $(seq 1 390); do
    adb logcat -d -s AyaoriProof:I AndroidRuntime:E > evidence/launch.log
    if grep -Eq 'AyaoriProof: TEST_(OK|FAILED)|AndroidRuntime: Process: dev\.ayaoriqa,' evidence/launch.log; then break; fi
    sleep 3
done
cat evidence/launch.log
adb logcat -d | grep -E 'avc:.*(ayaori|box64|wine)|Fatal signal.*(box64|wine)' | tail -40 > evidence/denials.log || true
cat evidence/denials.log
check_user
dest=/sdcard/Android/data/dev.ayaoriqa/files
adb pull "$dest/app.log" evidence/app.log
tail -45 evidence/app.log
grep -F TEST_OK evidence/launch.log
for pass in replay silent repeat; do
    adb pull "$dest/$pass.wav" "evidence/app-$pass.wav"
done
test "$(grep -c '^box PID=' evidence/app.log)" -ge 3
for f in host.exe notes.csv note-expression-synth.vst3/Contents/x86_64-win/note-expression-synth.vst3; do
    grep -Fx "$(grep -F "  $f" control/SHA256SUMS | tr -d '\r')" evidence/app.log
done
if ! command -v sha256sum >/dev/null; then
    sha256sum() { shasum -a 256 "$@"; }
    export -f sha256sum
fi
bash experiments/vst3-arm64/check.sh app
