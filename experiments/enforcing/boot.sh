#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
mkdir -p evidence
uname -a
test "$(uname -m)" = arm64
export ANDROID_HOME="$RUNNER_TEMP/ayaori-sdk" ANDROID_AVD_HOME="$RUNNER_TEMP/ayaori-avds"
export ANDROID_SDK_ROOT="$ANDROID_HOME" ANDROID_EMULATOR_HOME="$RUNNER_TEMP/ayaori-emu"
export ANDROID_SERIAL=emulator-5576
img=system-images/android-33/default
avd="$ANDROID_AVD_HOME/Proof.avd"
mkdir -p "$avd" "$ANDROID_EMULATOR_HOME" "$ANDROID_HOME/$img"
get() {
    curl -fsSL --retry 3 "https://dl.google.com/android/repository/$1" -o pkg.zip
    echo "$2  pkg.zip" | shasum -a 1 -c -
    unzip -qo pkg.zip -d "$3"
    rm pkg.zip
}
# Hashes from Google's repository2-4.xml and sys-img/android/sys-img2-4.xml.
get platform-tools_r37.0.4-darwin.zip d3a7b6bec229a1f6d4a820ca5b22eefbafdeb08f "$ANDROID_HOME"
get emulator-darwin_aarch64-16970787.zip 3ec739595d44092e835f006d806dd380bc8d6dd7 "$ANDROID_HOME"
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
hw.gpu.enabled=yes
hw.gpu.mode=swiftshader
disk.dataPartition.size=3G
image.sysdir.1=$img/arm64-v8a/
tag.id=default
tag.display=Default
target=android-33
INI
emulator -version
emulator -list-avds
sysctl kern.hv_support || true
accel=off
# Hosted Apple silicon has no nested HVF, even if the host probe reports 0.
emulator -accel-check > evidence/accel.log 2>&1 || true
export ANDROID_I_WANT_MY_TCG=yes
cat evidence/accel.log
echo "acceleration=$accel"
adb start-server
emulator -avd Proof -port 5576 -accel "$accel" -no-window -no-snapshot \
    -no-audio -no-boot-anim -no-metrics -gpu swiftshader -show-kernel > emulator.log 2>&1 &
pid=$!
cleanup() {
    tail -120 emulator.log > evidence/boot.log
    tail -18 emulator.log
    kill "$pid" 2>/dev/null || true
}
trap cleanup EXIT
for n in $(seq 1 270); do
    kill -0 "$pid" || exit 1
    if [[ $(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r' || true) = 1 ]]; then break; fi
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
bash experiments/enforcing/replay.sh
