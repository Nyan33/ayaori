#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Sourced by the disposable AVD replay. Only read state; never unlock,
# restart, disable or otherwise alter the VM's Android services.
# Host observer on this fresh, disposable AVD only. Read the original
# buffers from their beginning (no -c, no size change). A process start
# proves that event tags are being decoded; absence of ANR alone does not.
start_watch() {
    (adb wait-for-device && exec adb logcat -b events -b system -v threadtime \
        -s am_proc_start:V am_anr:V ActivityManager:E) \
        >> evidence/anr.log 2>> evidence/logcat-stderr.log &
    export AVD_LOG_PID=$!
}
anr_seen() {
    grep -Eq '(^|[[:space:]])(am_anr[[:space:]]*:|ActivityManager[[:space:]]*:[[:space:]]*ANR in )' evidence/anr.log
}
observer_ready() {
    grep -Eq '(^|[[:space:]])am_proc_start[[:space:]]*:' evidence/anr.log
}
healthy() {
    if ! kill -0 "$AVD_LOG_PID" 2>/dev/null || ! observer_ready || anr_seen; then
        echo 'AVD_HEALTH_BLOCKED: ANR or disconnected event stream' | tee -a evidence/readiness.log
        return 1
    fi
}

home_snapshot() {
    timeout -k 5 35 adb shell '
        p=$(pidof system_server) || exit 1
        home=$(cmd package resolve-activity --brief --user 0 \
            -a android.intent.action.MAIN -c android.intent.category.HOME | tail -n 1)
        focus=$(dumpsys window displays | grep "mCurrentFocus=") || exit 1
        [ "$p" = "$(pidof system_server)" ] || exit 1
        echo "$p|$home|$focus"
    ' | tr -d '\r'
}
valid_home() {
    # Never type through setup, keyguard, FallbackHome, a dialog or
    # multiple focused displays. Compare packages, not component aliases.
    local pattern='^([0-9]+)\|(com\.android\.launcher3?)/[A-Za-z0-9._$]+\|[[:blank:]]*mCurrentFocus=Window\{[a-f0-9]+ u0 ([a-z0-9.]+)/[A-Za-z0-9._$]+\}$'
    [[ $1 =~ $pattern && ${BASH_REMATCH[1]} == "$pm_pid" && ${BASH_REMATCH[2]} == "${BASH_REMATCH[3]}" ]]
}
wait_home() {
    local phase=$1 delay=$2 deadline=$((SECONDS + 540)) last='' sample='' since=0 count=0
    while (( SECONDS < deadline )); do
        healthy || return 1
        if sample=$(home_snapshot) && valid_home "$sample"; then
            if [[ "$sample" != "$last" ]]; then
                last=$sample
                since=$SECONDS
                count=0
            fi
            count=$((count+1))
            echo "Home $phase stable=$((SECONDS-since))s $sample" | tee -a evidence/readiness.log
            if (( count >= 2 && SECONDS-since >= delay )); then
                healthy || return 1
                echo "HOME_READY $phase stable=$((SECONDS-since))s" | tee -a evidence/readiness.log
                return 0
            fi
        else
            last=''
            count=0
            echo "Waiting for Home $phase: $sample" | tee -a evidence/readiness.log
        fi
        sleep 20
    done
    capture_system home
    return 1
}

pm_snapshot() {
    # Never infer absence from an empty or failed query. Require a live
    # PackageManager listing the OS itself, with one stable system_server.
    timeout -k 5 30 adb shell '
        p=$(pidof system_server) || exit 1
        [ "$(getprop sys.boot_completed)" = 1 ] || exit 1
        # sys.boot_completed may remain 1 across a system_server restart.
        # PackageManager can already answer before credential-protected
        # storage is usable. Check current ActivityManager, not a property.
        [ "$(cmd activity get-started-user-state 0)" = RUNNING_UNLOCKED ] || exit 1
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
    local last='' sample='' deadline=$((SECONDS + 540)) since=0 count=0
    while (( SECONDS < deadline )); do
        healthy || return 1
        if sample=$(pm_snapshot) && [[ $sample =~ ^[0-9]+\ (installed|absent)$ ]]; then
            if [[ "$sample" != "$last" ]]; then
                last=$sample
                since=$SECONDS
                count=0
            fi
            count=$((count+1))
            echo "PackageManager snapshot: $sample unlocked stable=$((SECONDS-since))s" | tee -a evidence/readiness.log
            # A large APK can otherwise overlap late service ANRs on TCG.
            if (( count >= 3 && SECONDS-since >= 45 )); then
                read -r pm_pid pm_state <<< "$sample"
                return 0
            fi
        else
            last=''
            count=0
            echo "Waiting for system_server and unlocked user at replay $SECONDS s" | tee -a evidence/readiness.log
        fi
        sleep 15
    done
    capture_system readiness
    return 1
}
