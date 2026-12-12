#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Runs under the installed APK UID. No root, chroot or capability grants.
set -eu
out=$1
uid=$2
box=$4
who() {
    echo "$1 PID=$2"
    grep -E '^(Uid|CapEff):' "/proc/$2/status"
    if [ "$1" != launcher ]; then tr '\000' ' ' < "/proc/$2/cmdline"; echo; fi
    grep -Eq "^Uid:[[:space:]]+$uid[[:space:]]+$uid[[:space:]]+$uid[[:space:]]+$uid$" "/proc/$2/status" || exit 1
    grep -Eq '^CapEff:[[:space:]]+0+$' "/proc/$2/status"
}
who app "$3"
who launcher "$$"
echo "install path=$box"
ls -lZ "$box"
echo "SELinux context: $(cat /proc/self/attr/current)"
[ -x "$box" ] && [ ! -w "$box" ] || exit 1
r=/data/data/dev.ayaoriqa/files/rootfs
mkdir -p tmp usr/tmp home/xuser
sha256sum "$box" opt/wine/bin/wine opt/wine/bin/wineserver opt/wine/lib/wine/x86_64-windows/ntdll.dll
cd work
sha256sum host.exe notes.csv note-expression-synth.vst3/Contents/x86_64-win/note-expression-synth.vst3
w='Z:\data\data\dev.ayaoriqa\files\rootfs\work'
render() {
    extra=''
    if [ "$pass" = silent ]; then extra=--silent; fi
    # Installed APK paths include '='. Give toybox a literal command first
    # so it cannot consume a randomized native path as another NAME=VALUE.
    /system/bin/toybox env -i HOME="$r/home/xuser" USER=xuser TMPDIR="$r/tmp" \
        PATH="$r/opt/wine/bin:$r/usr/bin:/system/bin" PREFIX="$r/usr" \
        PROTON_NO_NTSYNC=1 WINE_NO_DUPLICATE_EXPLORER=1 \
        BOX64_LOG=1 BOX64_DYNAREC=1 WINEPREFIX="$r/home/xuser/prefix" WINEARCH=win64 \
        WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree,mshtml=' WINEDEBUG=fixme-all \
        /system/bin/sh -c 'exec "$@"' launch "$box" "$r/opt/wine/bin/wine" "$w\\host.exe" \
        "$w\\note-expression-synth.vst3" "$w\\notes.csv" "$w\\$pass.wav" $extra &
    pid=$!
    sleep 0.04
    if [ -e "/proc/$pid/status" ]; then
        who box "$pid" || exit 1
    else
        wait "$pid" || exit $?
        exit 1
    fi
    wait "$pid"
}
for pass in replay silent repeat; do
    code=0
    render || code=$?
    if [ "$code" = 53 ] && [ "$pass" = replay ]; then
        ls -l "$r/home/xuser/prefix/dosdevices"
        ln -s "$r/work" "$r/home/xuser/prefix/dosdevices/w:"
        w='W:'
        render
    elif [ "$code" != 0 ]; then
        exit "$code"
    fi
    cp "$pass.wav" "$out/"
done
