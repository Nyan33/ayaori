#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# This script runs via Android's own shell, not the Linux control path.
set -eu
g=/data/local/tmp/ayaori
# docker cp may preserve the runner UID; Wine requires a private prefix owned by its caller.
chown -R 0:0 "$g/home/xuser" "$g/out"
chmod 700 "$g/home/xuser"
mount -o bind /proc "$g/proc"
mount -o bind /sys "$g/sys"
mount -o bind /dev "$g/dev"
printf 'root:x:0:0:Wine:/home/xuser:/bin/false\n' > "$g/etc/passwd"
printf 'root:x:0:\n' > "$g/etc/group"
run() {
    /system/bin/toybox env -i PATH=/opt/wine/bin:/usr/local/bin:/usr/bin:/bin \
        WINEPREFIX=/home/xuser/prefix HOME=/home/xuser USER=root TMPDIR=/tmp \
        WINEARCH=win64 WINEDEBUG=fixme-all WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree,mshtml=' \
        BOX64_LOG=1 BOX64_DYNAREC=1 BOX64_NOBANNER=0 \
        /system/bin/toybox chroot "$g" /usr/local/bin/box64 "$@"
}
run -v
run /opt/wine/bin/wine --version
for pass in replay silent repeat; do
    extra=''
    if [ "$pass" = silent ]; then extra=--silent; fi
    run /opt/wine/bin/wine 'Z:\work\host.exe' 'Z:\work\note-expression-synth.vst3' \
        'Z:\work\notes.csv' "Z:\\out\\$pass.wav" $extra
done
sync
