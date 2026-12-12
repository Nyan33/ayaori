#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Use a fake monotonic clock and service snapshots. Never call ADB.
set -euo pipefail
source "$(dirname "$0")/../ready.sh"
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
cd "$scratch"
mkdir evidence
# Run the actual guest-side shell expression against inert service stubs.
(
    timeout() {
        [[ $4 == adb && $5 == shell ]] || exit 1
        bash -c "$6"
    }
    pidof() { echo 2151; }
    getprop() { echo 1; }
    cmd() { [[ $* == "activity get-started-user-state 0" ]] && echo "$state"; }
    pm() { [[ $* == "list packages --user 0" ]] && printf '%s\n' "$apps"; }
    export -f pidof getprop cmd pm
    export state=BOOTING apps=package:android
    if pm_snapshot; then exit 1; fi
    state=RUNNING_UNLOCKED
    test "$(pm_snapshot)" = "2151 absent"
    apps=''
    if pm_snapshot; then exit 1; fi
    apps=$'package:android\npackage:dev.ayaoriqa'
    test "$(pm_snapshot)" = "2151 installed"
)
sleep() { SECONDS=$((SECONDS+$1)); }
capture_system() { echo "$1" > capture; }
pm_snapshot() {
    local attempt
    read -r attempt < steps
    echo $((attempt+1)) > steps
    case "$attempt" in
      0|1|2) echo '581 absent';;
      3|4) return 1;; # system_server restart
      5|6) echo '2151 absent';;
      7) echo '2151';; # partial reply is not absence
      *) echo '2151 installed';;
    esac
}
echo 0 > steps
wait_pm > /dev/null
test "$pm_pid $pm_state" = '2151 installed'
test "$(cat steps)" -ge 12
test ! -e capture
pm_snapshot() { return 1; }
if wait_pm > /dev/null; then exit 1; fi
test "$(cat capture)" = readiness
echo 'VM_READINESS_OK unstable service, lost install reply and timeout'
