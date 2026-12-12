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
adb shell am start -W -n dev.ayaoriqa/.Proof
for _ in $(seq 1 660); do
    adb logcat -d -s AyaoriProof:I AndroidRuntime:E > evidence/launch.log
    if grep -Eq 'AyaoriProof: TEST_(OK|FAILED)|AndroidRuntime: Process: dev\.ayaoriqa,' evidence/launch.log; then break; fi
    sleep 3
done
grep -v 'AyaoriProof: TRACE ' evidence/launch.log || true
adb logcat -d | grep -E 'avc:.*(ayaori|box64|wine)|Fatal signal.*(box64|wine)' | tail -40 > evidence/denials.log || true
cat evidence/denials.log
check_user
python3 - <<'PY'
from pathlib import Path
import base64, re
log=Path('evidence/launch.log').read_text(errors='replace')
chunks=re.findall(r'AyaoriProof: TRACE (\d+)/(\d+) (\S+)',log)
data=bytearray()
total=int(chunks[0][1]) if chunks else 0
for offset,size,encoded in chunks:
    if int(offset)!=len(data) or int(size)!=total:
        raise ValueError('out-of-order or missing app trace')
    data.extend(base64.b64decode(encoded,validate=True))
if not total or len(data)!=total:
    raise ValueError('incomplete app trace')
Path('evidence/app.log').write_bytes(data)
PY
tail -45 evidence/app.log
grep -F TEST_OK evidence/launch.log
test "$(grep -c '^box PID=' evidence/app.log)" -ge 3
for f in host.exe notes.csv note-expression-synth.vst3/Contents/x86_64-win/note-expression-synth.vst3; do
    grep -Fx "$(grep -F "  $f" control/SHA256SUMS | tr -d '\r')" evidence/app.log
done
python3 experiments/enforcing/verify-log.py | tee evidence/app-result.txt
