#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
mkdir -p evidence
check_user() {
    test "$(adb shell getenforce | tr -d '\r')" = Enforcing
    test "$(adb shell getprop ro.product.cpu.abi | tr -d '\r')" = arm64-v8a
    test "$(adb shell id -u | tr -d '\r')" = 2000
}
capture_system() {
    timeout -k 5 45 adb logcat -d -b system -b events -b crash -t 800 \
        > "evidence/system-$1.log" 2>&1 || true
}
pm_snapshot() {
    # Never infer absence from an empty or failed query. Require a live
    # PackageManager listing the OS itself, with one stable system_server.
    timeout -k 5 30 adb shell '
        p=$(pidof system_server) || exit 1
        [ "$(getprop sys.boot_completed)" = 1 ] || exit 1
        apps=$(pm list packages --user 0) || exit 1
        echo "$apps" | grep -Fxq package:android || exit 1
        [ "$p" = "$(pidof system_server)" ] || exit 1
        if echo "$apps" | grep -Fxq package:dev.ayaoriqa; then
            echo "$p installed"
        else
            echo "$p absent"
        fi
    ' | tr -d '\r'
}
wait_pm() {
    local last='' sample='' deadline=$((SECONDS + 240))
    while (( SECONDS < deadline )); do
        if sample=$(pm_snapshot) && [[ $sample =~ ^[0-9]+\ (installed|absent)$ ]]; then
            echo "PackageManager snapshot: $sample" | tee -a evidence/readiness.log
            if [[ "$sample" = "$last" ]]; then
                read -r pm_pid pm_state <<< "$sample"
                return 0
            fi
            last=$sample
        else
            last=''
        fi
        sleep 8
    done
    capture_system readiness
    return 1
}
check_user
# Stage once over ADB, separate from the Binder installation request.
staged=/data/local/tmp/ayaori-proof.apk
timeout -k 10 600 adb push test.apk "$staged"
wait_pm
test "$pm_state" = absent
for attempt in 1 2; do
    check_user
    previous_pid=$pm_pid
    log="evidence/install-$attempt.log"
    if timeout -k 10 600 adb shell pm install "$staged" > "$log" 2>&1 &&
        grep -Eq '^Success[[:space:]]*$' "$log"; then
        cat "$log"
        break
    fi
    cat "$log"
    capture_system "$attempt"
    if grep -Eq 'INSTALL_(FAILED|PARSE)|SecurityException|Permission denied' "$log"; then exit 1; fi
    wait_pm
    if [[ $pm_state = installed ]]; then
        echo 'PackageManager committed the APK before the response was lost.'
        break
    fi
    test "$attempt" = 1
    if [[ $previous_pid = "$pm_pid" ]] && ! grep -Eq "Can't find service: package|DeadObjectException" "$log"; then
        exit 1
    fi
    echo 'Retry once after confirmed service loss and verified package absence.'
done
check_user
adb shell dumpsys package dev.ayaoriqa | grep -E 'userId=|targetSdk=|versionCode=' | tee evidence/package.log
grep -F 'targetSdk=35' evidence/package.log
args=()
if [[ ${INTEGRATED:-false} == true ]]; then
    [[ ${GUI_ONLY:-false} != true ]] || { echo "conflicting test modes"; exit 2; }
    args=(--ez integrated true)
elif [[ ${GUI_ONLY:-false} == true ]]; then
    args=(--ez guiOnly true)
fi
if [[ ${DEXED_WINDOW:-false} == true ]]; then
    [[ ${DEXED:-false} == true && ${RECOVERY:-false} != true ]] || exit 2
    [[ ${GUI_ONLY:-false} == true || ${INTEGRATED:-false} == true ]] || exit 2
    args+=(--ez dexedWindow true)
elif [[ ${DEXED:-false} == true ]]; then
    [[ ${GUI_ONLY:-false} != true && ${INTEGRATED:-false} != true ]] || exit 2
    args=(--ez dexed true)
fi
if [[ ${RECOVERY:-false} == true ]]; then
    [[ ${DEXED:-false} == true ]] || { echo 'recovery requires Dexed'; exit 2; }
    args+=(--ez recovery true)
fi
# Subscribe before launch. Re-reading only the current logcat ring loses
# early worker reports on long TCG runs. The observer never clears logs or
# changes device buffer sizes. Only this activity's lines enter evidence.
device_log=$(mktemp "$RUNNER_TEMP/ayaori-activity.XXXXXXXX")
adb logcat -T 1 -v threadtime -s AyaoriProof:I AndroidRuntime:E > "$device_log" &
observer=$!
snapshot() {
    awk '/[[:space:]]AyaoriProof: |AndroidRuntime: Process: dev\.ayaoriqa,/ { print }' "$device_log" > evidence/launch.log
}
stop_observer() {
    kill "$observer" 2>/dev/null || true
    wait "$observer" 2>/dev/null || true
    snapshot
}
trap stop_observer EXIT
adb shell am start -W -n dev.ayaoriqa/.Proof "${args[@]}"
tapped=0
captured=0
progress=0
for _ in $(seq 1 1050); do
    kill -0 "$observer" 2>/dev/null || { echo "lost activity log stream"; exit 1; }
    snapshot
    current=$(grep -cF 'AyaoriProof: EDITOR_PROGRESS ' evidence/launch.log || true)
    if (( current > progress )); then
        grep -F 'AyaoriProof: EDITOR_PROGRESS ' evidence/launch.log | tail -n "+$((progress+1))"
        progress=$current
    fi
    if [[ $tapped = 0 ]] && grep -q 'AyaoriProof: FRAME_BEFORE' evidence/launch.log; then
        target=$(sed -nE 's/^.*AyaoriProof: FRAME_BEFORE x=([0-9]+) y=([0-9]+).*$/\1 \2/p' evidence/launch.log | tail -1)
        read -r sx sy <<< "$target"
        test "$sx" -gt 0; test "$sy" -gt 0
        adb exec-out screencap -p > evidence/vst3-android-before.png
        adb shell input tap "$sx" "$sy"
        tapped=1
    fi
    if [[ $captured = 0 ]] && grep -q 'AyaoriProof: FRAME_AFTER' evidence/launch.log; then
        adb exec-out screencap -p > evidence/vst3-android-after.png
        captured=1
    fi
    if grep -Eq 'AyaoriProof: TEST_(OK|FAILED)|AndroidRuntime: Process: dev\.ayaoriqa,' evidence/launch.log; then break; fi
    sleep 3
done
stop_observer
trap - EXIT
grep -Ev 'AyaoriProof: (TRACE|GUI|MISSING|IDLE) ' evidence/launch.log || true
adb logcat -d | grep -E 'avc:.*(ayaori|box64|wine)|Fatal signal.*(box64|wine)' | tail -40 > evidence/denials.log || true
cat evidence/denials.log
check_user
python3 - <<'PY'
from pathlib import Path
import base64, re
log=Path('evidence/launch.log').read_text(errors='replace')
for label,name in [('GUI','editor'),('TRACE','app'),('MISSING','missing'),('IDLE','idle')]:
    if 'AyaoriProof: '+label+' ' not in log: continue
    chunks=re.findall(r'AyaoriProof: '+label+r' (\d+)/(\d+) (\S+)',log)
    data=bytearray()
    total=int(chunks[0][1]) if chunks else 0
    for offset,size,encoded in chunks:
        if int(offset)!=len(data) or int(size)!=total:
            raise ValueError('out-of-order or missing '+name+' trace')
        data.extend(base64.b64decode(encoded,validate=True))
    if not total or len(data)!=total:
        print('incomplete '+name+' trace')
        continue
    Path('evidence/'+name+'.log').write_bytes(data)
PY
if [[ -f evidence/editor.log ]]; then tail -35 evidence/editor.log; fi
grep -F TEST_OK evidence/launch.log
if [[ ${INTEGRATED:-false} == true ]]; then
    python3 -B experiments/live/check_integrated.py evidence
elif [[ ${GUI_ONLY:-false} == true ]]; then
    grep -F 'GUI_ONLY audio not tested' evidence/launch.log
    ! grep -Fq 'TRACK_READY' evidence/launch.log || exit 1
else
    tail -45 evidence/app.log
    grep -F 'box PID=' evidence/app.log
    grep -F 'SELinux context: u:r:untrusted_app:' evidence/app.log
    while IFS= read -r line; do grep -Fx "$line" evidence/app.log; done < evidence/workers.sha256
    grep -F 'IAudioProcessor ready, realtime F32 stereo 48000 Hz' evidence/app.log
    grep -F 'STREAM_END batches=48 process=768 events=4' evidence/app.log
    if [[ ${DEXED:-false} == true ]]; then
        grep -F 'DEXED_DSP_ONLY' evidence/launch.log
        grep -F 'processor: Dexed class=ABCDEF019182FAEB4447534244657864 version=1.1.1' evidence/app.log
        grep -F 'TRACK_END played=196608 ' evidence/launch.log
        if [[ ${RECOVERY:-false} == true ]]; then
            grep -F 'MISSING_REJECTED' evidence/launch.log
            grep -F 'BLOCKED_PIPE_STOPPED' evidence/launch.log
            grep -F 'FAIL: VST3 module load:' evidence/missing.log
            grep -F 'processor: Dexed class=ABCDEF019182FAEB4447534244657864' evidence/idle.log
            grep -F 'STREAM_EXIT pid=' evidence/app.log | grep -F 'status=0'
            for log in evidence/{missing,idle}.log; do
                grep -F 'SELinux context: u:r:untrusted_app:' "$log"
                grep -Eq '^STREAM_EXIT pid=[0-9]+ status=[1-9][0-9]*$' "$log"
                while IFS= read -r line; do grep -Fx "$line" "$log"; done < evidence/workers.sha256
            done
            echo RECOVERED_TRACK_OK
        fi
        cp workers/dexed.json evidence/dexed-windows.json
        echo 'DEXED_TRACK_OK (independent QEMU monitor still required)'
        exit 0
    fi
    grep -F 'TRACK_END played=' evidence/launch.log | grep -F "sha256=$(tr -d '\r\n' < workers/stream.sha256)"
    echo "STREAM_AND_TRACK_OK"
fi
grep -F 'server PID=' evidence/editor.log
grep -F 'desktop PID=' evidence/editor.log
grep -F 'box PID=' evidence/editor.log
grep -F 'SELinux context: u:r:untrusted_app:' evidence/editor.log
while IFS= read -r line; do grep -Fx "$line" evidence/editor.log; done < evidence/workers.sha256
test "$tapped:$captured" = 1:1
grep -F 'TAP_SENT x=' evidence/launch.log
grep -F 'EDITOR_EXIT=0' evidence/launch.log
grep -F 'X11_OK uid=' evidence/editor.log
if [[ ${DEXED_WINDOW:-false} == true ]]; then
    grep -F 'DEXED_WINDOW real JUCE controller' evidence/launch.log
    grep -F 'UI processor: ABCDEF019182FAEB4447534244657864' evidence/editor.log
    grep -F 'DEXED_CONTROLLER params=' evidence/editor.log
    grep -F 'EDITOR_OK parameter=Mono_Mode ' evidence/editor.log
else
    grep -F 'EDITOR_OK parameter=Bypass_Note_Expression ' evidence/editor.log
fi
grep -F 'SURFACE_OK side=before' evidence/launch.log
grep -F 'SURFACE_OK side=after' evidence/launch.log
grep -F 'REOPEN_OK normalized=1' evidence/editor.log
grep -F 'VST_VIEW_REMOVED cycle=2' evidence/editor.log
test -s evidence/vst3-android-before.png && test -s evidence/vst3-android-after.png
javac -d "$RUNNER_TEMP/capture-test" experiments/enforcing/tests/CaptureProof.java
java -Djava.awt.headless=true -cp "$RUNNER_TEMP/capture-test" dev.ayaoriqa.CaptureProof evidence \
    | tee evidence/compositor.log
echo ANDROID_WINDOW_OK
