#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
mkdir -p evidence
uname -a
test "$(uname -m)" = aarch64
export ANDROID_HOME="$RUNNER_TEMP/ayaori-sdk" ANDROID_AVD_HOME="$RUNNER_TEMP/ayaori-avds"
export ANDROID_SDK_ROOT="$ANDROID_HOME" ANDROID_EMULATOR_HOME="$RUNNER_TEMP/ayaori-emu"
export ANDROID_SERIAL=emulator-5576 QT_QPA_PLATFORM=offscreen
img=system-images/android-33/default
avd="$ANDROID_AVD_HOME/Proof.avd"
mkdir -p "$avd" "$ANDROID_EMULATOR_HOME" "$ANDROID_HOME/$img"
get() {
    curl -fsSL --retry 3 "https://dl.google.com/android/repository/$1" -o pkg.zip
    echo "$2  pkg.zip" | sha1sum -c -
    unzip -qo pkg.zip -d "$3"
    rm pkg.zip
}
# The standalone Linux ARM64 host binary is not published by Google.
# Its public release digest matches Microsoft's independent Android tester notes.
release=v2.12.0-19097-g85fa07f04ef
asset=sdk-repo-linux_aarch64-emulator-standalone-0.zip
curl -fsSL --retry 3 "https://github.com/Changqing-JING/android-emulator-aarch64-linux/releases/download/$release/$asset" -o emu.zip
echo "67ce4f576687b067d9b36668405b86b9749745d67d31037616aac12c49c63a65  emu.zip" | sha256sum -c -
unzip -qo emu.zip -d "$ANDROID_HOME"
rm emu.zip
sudo apt-get update -qq
sudo apt-get install -y --no-install-recommends adb libpcre2-16-0 libpulse0 libnss3 libxkbcommon0
mkdir -p "$ANDROID_HOME/platform-tools" "$ANDROID_HOME/platforms"
ln -s "$(command -v adb)" "$ANDROID_HOME/platform-tools/adb"
# No repository or Actions credentials are supplied to the emulator process.
get sys-img/android/arm64-v8a-33_r02.zip 69883e92b77f8705af135ee86e1d87589f8f113e "$ANDROID_HOME/$img"
export PATH="$ANDROID_HOME/emulator:$ANDROID_HOME/platform-tools:$PATH"
echo "path=$avd" > "$ANDROID_AVD_HOME/Proof.ini"
echo "target=android-33" >> "$ANDROID_AVD_HOME/Proof.ini"
cat > "$avd/config.ini" <<INI
AvdId=Proof
abi.type=arm64-v8a
hw.cpu.arch=arm64
hw.cpu.ncore=2
hw.ramSize=2048
hw.lcd.width=480
hw.lcd.height=800
hw.lcd.density=240
hw.keyboard=yes
hw.audioOutput=yes
hw.audioInput=no
hw.gpu.enabled=yes
hw.gpu.mode=swiftshader_indirect
disk.dataPartition.size=3G
image.sysdir.1=$ANDROID_HOME/$img/arm64-v8a/
tag.id=default
tag.display=Default
target=android-33
INI
emulator -version
emulator -list-avds
ls -l /dev/kvm || true
accel=off
extra=()
if [[ -r /dev/kvm && -w /dev/kvm ]] && emulator -accel-check > evidence/accel.log 2>&1 && tr '\n' ' ' < evidence/accel.log | grep -Eq 'accel:[[:space:]]*0([[:space:]]|$)'; then
    accel=auto
else
    # The AArch64 front end otherwise defaults to gic-version=host,
    # which requires KVM even when the CPU uses software translation.
    export ANDROID_I_WANT_MY_TCG=yes
    extra=(-qemu -machine type=virt,gic-version=3 -cpu cortex-a57)
    echo "Software emulation: ${extra[*]}" >> evidence/accel.log
fi
cat evidence/accel.log
echo "acceleration=$accel"
source experiments/live/capture.sh
if [[ ${GUI_ONLY:-false} == true ]]; then
    echo 'Android editor only. Audio and output analysis are not part of this run.'
    audio_args=(-no-audio)
else
    audio_setup
    audio_args=(-audio wav)
fi
adb start-server
emulator -avd Proof -port 5576 -accel "$accel" -no-window -no-snapshot \
    "${audio_args[@]}" -no-boot-anim -no-metrics -gpu swiftshader_indirect -show-kernel "${extra[@]}" > emulator.log 2>&1 &
pid=$!
cleanup() {
    cp emulator.log evidence/boot.log
    grep -Ei 'GICv3: CPU|Linux version|^qemu-system-|Kernel panic|^FATAL' emulator.log | tail -15 || true
    tail -18 emulator.log
    kill "$pid" 2>/dev/null || true
    audio_cleanup
}
trap cleanup EXIT
# The job reserves 75 minutes for boot, install and replay. Stop early
# enough to collect diagnostics and close the VM even on a stalled boot.
for n in $(seq 1 270); do
    (( SECONDS < 1500 )) || { echo "Android boot budget exhausted"; exit 1; }
    kill -0 "$pid" || exit 1
    # The emulator launcher can outlive a failed QEMU child.
    if grep -Eq '^qemu-system-aarch64(-headless)?: .*(requires KVM|failed to initialize|invalid accelerator|unable to find CPU|[Uu]nsupported machine type|Property .* not found)|^FATAL[[:space:]]+\||Kernel panic - not syncing' emulator.log; then
        echo 'Emulator initialization failed; see boot.log'
        exit 1
    fi
    if [[ $(timeout 10 adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r' || true) = 1 ]]; then break; fi
    if (( n % 15 == 1 )); then adb devices -l; tail -3 emulator.log; fi
    sleep 4
done
{
    adb shell id
    adb shell getprop ro.build.fingerprint
    adb shell getprop ro.product.cpu.abi
    adb shell getprop sys.boot_completed
    adb shell getenforce
} | tee evidence/device.log
test "$(adb shell getprop sys.boot_completed | tr -d '\r')" = 1
test "$(adb shell getprop ro.product.cpu.abi | tr -d '\r')" = arm64-v8a
test "$(adb shell getenforce | tr -d '\r')" = Enforcing
echo "Android boot completed at VM $SECONDS s" | tee -a evidence/readiness.log
bounded_replay() {
    local remaining=$((4200-SECONDS))
    if (( remaining <= 0 )); then echo 'VM replay budget exhausted'; return 1; fi
    echo "Replay budget $remaining s" | tee -a evidence/readiness.log
    timeout -k 15 "$remaining" bash experiments/enforcing/replay.sh
}
if [[ ${GUI_ONLY:-false} == true ]]; then
    bounded_replay
    exit 0
fi
audio_begin
replay_status=0
bounded_replay || replay_status=$?
monitor_status=0
audio_end || monitor_status=$?
echo "stream status=$replay_status, output monitor status=$monitor_status"
test "$replay_status" = 0
test "$monitor_status" = 0
if [[ ${INTEGRATED:-false} == true ]]; then
    python3 -B experiments/live/check_integrated.py evidence --monitor
elif [[ ${DEXED:-false} == true ]]; then
    proof=()
    if [[ ${RECOVERY:-false} == true ]]; then proof+=(--recovery); fi
    python3 -B experiments/live/dexed_evidence.py evidence "${proof[@]}"
fi
