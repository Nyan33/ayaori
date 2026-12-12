#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
mkdir -p evidence
uname -a
test "$(uname -m)" = aarch64
export ANDROID_HOME="$RUNNER_TEMP/ayaori-sdk" ANDROID_AVD_HOME="$RUNNER_TEMP/ayaori-avds"
export ANDROID_SDK_ROOT="$ANDROID_HOME" ANDROID_EMULATOR_HOME="$RUNNER_TEMP/ayaori-emu"
export ANDROID_SERIAL=emulator-5576 QT_QPA_PLATFORM=offscreen
api=${STOCK_API:-33}
case "$api" in
    33) image=arm64-v8a-33_r02.zip; hash=69883e92b77f8705af135ee86e1d87589f8f113e; cores=2; ram=2048;;
    34) image=arm64-v8a-34_r04.zip; hash=d9f2011131919abe952814e041f16f317242c3fa; cores=3; ram=3072;;
    *) echo "Unsupported AOSP image"; exit 1;;
esac
img=system-images/android-$api/default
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
get "sys-img/android/$image" "$hash" "$ANDROID_HOME/$img"
echo "AVD image=$image sha1=$hash cores=$cores ram=$ram" | tee evidence/readiness.log
export PATH="$ANDROID_HOME/emulator:$ANDROID_HOME/platform-tools:$PATH"
echo "path=$avd" > "$ANDROID_AVD_HOME/Proof.ini"
echo "target=android-$api" >> "$ANDROID_AVD_HOME/Proof.ini"
cat > "$avd/config.ini" <<INI
AvdId=Proof
abi.type=arm64-v8a
hw.cpu.arch=arm64
hw.cpu.ncore=$cores
hw.ramSize=$ram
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
target=android-$api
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
source experiments/enforcing/ready.sh
start_watch
cleanup() {
    local result=$?
    if (( result != 0 )) && timeout 4 adb get-state 2>/dev/null | grep -Fxq device; then
        # The guest stays untouched. ADB shell may be denied access to
        # individual diagnostics; preserve these errors instead of escalating.
        timeout -k 3 15 adb shell '
            date; uptime; cat /proc/loadavg /proc/meminfo
            cat /proc/pressure/cpu /proc/pressure/memory /proc/pressure/io
            dumpsys window displays | grep "mCurrentFocus="
        ' > evidence/blocked-resources.log 2>&1 || true
        for what in lastanr lastanr-traces; do
            timeout -k 3 25 adb shell dumpsys activity "$what" \
                > "evidence/blocked-$what.log" 2>&1 || true
        done
        timeout -k 3 25 adb logcat -d -b system -b events -b crash -t 800 \
            > evidence/blocked-system.log 2>&1 || true
    fi
    kill "$AVD_LOG_PID" 2>/dev/null || true
    wait "$AVD_LOG_PID" 2>/dev/null || true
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
    if anr_seen; then echo 'ANR during boot: stop before input'; exit 1; fi
    if ! kill -0 "$AVD_LOG_PID" 2>/dev/null; then
        # adbd can connect before logd exists. Never restart a stream
        # after seeing its first event: gaps would invalidate this run.
        if observer_ready; then echo 'Lost boot event stream'; exit 1; fi
        start_watch
    fi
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
    adb shell 'echo sdk=$(getprop ro.build.version.sdk); echo cpu_online=$(cat /sys/devices/system/cpu/online); grep "^MemTotal:" /proc/meminfo'
    adb shell getprop ro.product.cpu.abi
    adb shell getprop sys.boot_completed
    adb shell getenforce
} | tee evidence/device.log
test "$(adb shell getprop sys.boot_completed | tr -d '\r')" = 1
test "$(adb shell getprop ro.product.cpu.abi | tr -d '\r')" = arm64-v8a
test "$(adb shell getenforce | tr -d '\r')" = Enforcing
grep -Fx "sdk=$api" evidence/device.log
grep -Fx "cpu_online=0-$((cores-1))" evidence/device.log
healthy
echo "Android boot completed at VM $SECONDS s" | tee -a evidence/readiness.log
bounded_replay() {
    local remaining=$((4200-SECONDS))
    if (( remaining <= 0 )); then echo 'VM replay budget exhausted'; return 1; fi
    echo "Replay budget $remaining s" | tee -a evidence/readiness.log
    timeout -k 15 "$remaining" bash experiments/enforcing/replay.sh
}
if [[ ${GUI_ONLY:-false} == true ]]; then
    bounded_replay
    healthy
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
healthy
if [[ ${INTEGRATED:-false} == true ]]; then
    python3 -B experiments/live/check_integrated.py evidence --monitor
elif [[ ${DEXED:-false} == true ]]; then
    proof=()
    if [[ ${RECOVERY:-false} == true ]]; then proof+=(--recovery); fi
    python3 -B experiments/live/dexed_evidence.py evidence "${proof[@]}"
fi
