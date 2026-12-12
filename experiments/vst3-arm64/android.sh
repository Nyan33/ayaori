#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Only for a disposable ARM runner. Android userspace, shared Linux kernel.
set -euo pipefail
name=ayaori-arm-lab
# redroid/redroid:13.0.0_64only-240527, linux/arm64 manifest
image=redroid/redroid@sha256:c815ac1b1d5bd0a099b74c3e3e0eeea3b32bed8d7ab1f788c20fb74e35891716
sudo modprobe binder_linux devices=binder,hwbinder,vndbinder
# With CONFIG_ANDROID_BINDERFS the legacy nodes need not exist.
devices=()
if [[ ! -c /dev/binder ]]; then
    fs=/run/ayaori-binder
    sudo mkdir "$fs"
    sudo mount -t binder binder "$fs"
    cc -Wall -Werror experiments/vst3-arm64/binder.c -o binder-setup
    binary=$PWD/binder-setup
    (cd "$fs" && sudo "$binary")
    ls -l "$fs"
    for node in binder hwbinder vndbinder; do
        test -c "$fs/$node"
        devices+=(--device "$fs/$node:/dev/$node")
    done
fi
docker pull --platform linux/arm64 "$image"
# Android init requires the privileged container. No network, ADB port,
# credentials, Docker socket or host volume is shared with the guest.
docker run -itd --privileged -v /data "${devices[@]}" --network none --name "$name" "$image" \
    androidboot.use_memfd=1 androidboot.redroid_gpu_mode=guest \
    androidboot.redroid_width=480 androidboot.redroid_height=800 androidboot.redroid_fps=10
cleanup() {
    if [[ $? != 0 ]]; then
        docker inspect --format 'status={{.State.Status}} exit={{.State.ExitCode}} oom={{.State.OOMKilled}} error={{.State.Error}}' "$name" || true
        docker logs --tail 70 "$name" || true
        sudo dmesg | grep -Ei 'init: |binder:|servicemanager:|ueventd:|redroid:|apexd:|libprocessgroup:|logd:|hwservicemanager:' | tail -65 || true
        docker exec "$name" /system/bin/logcat -b crash -d -t 60 || true
    fi
    docker rm -fv "$name" >/dev/null
    if [[ -n ${fs:-} ]]; then sudo umount "$fs"; fi
}
trap cleanup EXIT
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
g=/data/local/tmp/ayaori
android mkdir -p "$g"
docker cp android-guest/. "$name:$g/"
android sh -c "cd $g/work && sha256sum host.exe notes.csv note-expression-synth.vst3/Contents/x86_64-win/note-expression-synth.vst3" \
    | tee evidence/android-inputs.sha256
for f in host.exe notes.csv note-expression-synth.vst3/Contents/x86_64-win/note-expression-synth.vst3; do
    grep -Fx "$(grep -F "  $f" evidence/inputs.sha256)" evidence/android-inputs.sha256
done
docker exec -i "$name" /system/bin/sh -e < experiments/vst3-arm64/android-guest.sh
for pass in replay silent repeat; do
    docker cp "$name:$g/out/$pass.wav" "evidence/android-$pass.wav"
done
