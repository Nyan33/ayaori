#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Only for a disposable ARM runner. Android userspace, shared Linux kernel.
set -euo pipefail
name=ayaori-arm-lab
# redroid/redroid:13.0.0_64only-240527, linux/arm64 manifest
image=redroid/redroid@sha256:c815ac1b1d5bd0a099b74c3e3e0eeea3b32bed8d7ab1f788c20fb74e35891716
# Redroid init mounts its own binderfs and allocates its device nodes.
# Injecting root-only /dev/binder entries would shadow its symlinks.
sudo modprobe binder_linux
grep -w binder /proc/filesystems
docker pull --platform linux/arm64 "$image"
# Android init requires the privileged container. No network, ADB port,
# credentials, Docker socket or host volume is shared with the guest.
docker run -itd --privileged -v /data --network none --name "$name" "$image" \
    androidboot.use_memfd=1 androidboot.redroid_gpu_mode=guest \
    androidboot.redroid_width=480 androidboot.redroid_height=800 androidboot.redroid_fps=10
cleanup() {
    if [[ $? != 0 ]]; then
        docker inspect --format 'status={{.State.Status}} exit={{.State.ExitCode}} oom={{.State.OOMKilled}} error={{.State.Error}}' "$name" || true
        docker logs --tail 70 "$name" || true
        head -5 evidence/android-startup.log || true
        sudo dmesg | grep -Ei 'init: |binder:|servicemanager:|ueventd:|redroid:|apexd:|libprocessgroup:|logd:|hwservicemanager:' | grep -Ei "fail|reboot|denied|binder|abort|signal 6" | head -100 || true
        docker exec "$name" /system/bin/logcat -d -s AndroidRuntime:E AyaoriProof:I || true
    fi
    docker rm -fv "$name" >/dev/null

}
trap cleanup EXIT
# Capture early userspace failures before init tears down the guest.
docker exec "$name" /system/bin/sh -c 'ls -l /dev/*binder*; /system/bin/logcat -b all -v brief "*:E"' > evidence/android-startup.log 2>&1 &
android() { docker exec "$name" /system/bin/"$@"; }
for _ in $(seq 1 90); do
    if [[ $(android getprop sys.boot_completed 2>/dev/null || true) == 1 ]]; then break; fi
    if [[ $(docker inspect -f '{{.State.Running}}' "$name") != true ]]; then break; fi
    sleep 2
done
for key in ro.build.fingerprint ro.build.version.release ro.product.cpu.abi sys.boot_completed; do
    echo "$key=$(android getprop "$key")"
done
android uname -a
android id
test "$(android getprop sys.boot_completed)" = 1
test "$(android getprop ro.product.cpu.abi)" = arm64-v8a
test "$(android getprop ro.build.version.release)" = 13
android service check activity | grep -F 'found' | grep -v 'not found'

echo "SELinux before: $(android getenforce || true)"
docker cp test.apk "$name:/data/local/tmp/probe.apk"
android pm install /data/local/tmp/probe.apk | grep Success
android dumpsys package dev.ayaoriqa | grep -E 'userId=|targetSdk=|versionCode=' | tee evidence/package.log
grep -Fw "targetSdk=${1:-28}" evidence/package.log
if [[ ${1:-28} = 35 ]]; then tr -d '\r' < control/SHA256SUMS > evidence/inputs.sha256; fi
android am start -W -n dev.ayaoriqa/.Proof
for _ in $(seq 1 200); do
    android logcat -d -s AyaoriProof:I > evidence/launch.log
    if grep -Eq 'TEST_OK|TEST_FAILED' evidence/launch.log; then break; fi
    sleep 2
done
cat evidence/launch.log
echo "SELinux after: $(android getenforce || true)"
dest=/data/media/0/Android/data/dev.ayaoriqa/files
android cat "$dest/app.log" > evidence/app.log
tail -45 evidence/app.log
grep -F TEST_OK evidence/launch.log
for pass in replay silent repeat; do
    android cat "$dest/$pass.wav" > "evidence/app-$pass.wav"
done
test "$(grep -c '^box PID=' evidence/app.log)" -ge 3
for f in host.exe notes.csv note-expression-synth.vst3/Contents/x86_64-win/note-expression-synth.vst3; do
    grep -Fx "$(grep -F "  $f" evidence/inputs.sha256)" evidence/app.log
done
bash experiments/vst3-arm64/check.sh app
