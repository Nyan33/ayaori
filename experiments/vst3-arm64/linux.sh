#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Only run in an ephemeral, private mount/PID/network namespace.
set -euo pipefail
mount --make-rprivate /
mount --bind /proc guest/proc
mount --bind /sys guest/sys
mount -o remount,bind,ro guest/sys
for d in null zero random urandom; do
    touch "guest/dev/$d"
    mount --bind "/dev/$d" "guest/dev/$d"
done
mkdir -p guest/dev/shm
mount -t tmpfs -o mode=1777 tmpfs guest/dev/shm
printf 'nobody:x:65534:65534:Wine:/home/xuser:/bin/false\n' > guest/etc/passwd
printf 'nogroup:x:65534:\n' > guest/etc/group
chown -R 65534:65534 guest/home/xuser guest/out
run() {
    env -i PATH=/usr/sbin:/opt/wine/bin:/usr/local/bin:/usr/bin:/bin \
        WINEPREFIX=/home/xuser/prefix HOME=/home/xuser USER=nobody TMPDIR=/tmp \
        WINEARCH=win64 WINEDEBUG=fixme-all WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree,mshtml=' \
        BOX64_LOG=1 BOX64_DYNAREC=1 BOX64_NOBANNER=0 \
        chroot --userspec=65534:65534 guest /usr/local/bin/box64 "$@"
}
run -v
run /opt/wine/bin/wine --version
for pass in replay silent repeat; do
    args=()
    if [[ $pass == silent ]]; then args+=(--silent); fi
    run /opt/wine/bin/wine 'Z:\work\host.exe' 'Z:\work\note-expression-synth.vst3' \
        'Z:\work\notes.csv' "Z:\\out\\$pass.wav" "${args[@]}"
    cp "guest/out/$pass.wav" "evidence/linux-$pass.wav"
done
