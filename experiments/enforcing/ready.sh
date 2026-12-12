#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Sourced by the disposable AVD replay. Only read state; never unlock,
# restart, disable or otherwise alter the VM's Android services.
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
