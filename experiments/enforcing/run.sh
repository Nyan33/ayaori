#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Runs under the installed APK UID. No root, chroot or capability grants.
set -eu
exec 3>&1 4<&0 1>&2
uid=$1
box=$3
who() {
    echo "$1 PID=$2"
    grep -E '^(Uid|CapEff):' "/proc/$2/status"
    if [ "$1" != launcher ]; then tr '\000' ' ' < "/proc/$2/cmdline"; echo; fi
    grep -Eq "^Uid:[[:space:]]+$uid[[:space:]]+$uid[[:space:]]+$uid[[:space:]]+$uid$" "/proc/$2/status" || exit 1
    grep -Eq '^CapEff:[[:space:]]+0+$' "/proc/$2/status"
}
who app "$2"
who launcher "$$"
echo "install path=$box"
ls -lZ "$box"
echo "SELinux context: $(cat /proc/self/attr/current)"
[ -x "$box" ] && [ ! -w "$box" ] || exit 1
r=/data/data/dev.ayaoriqa/files/rootfs
mkdir -p tmp usr/tmp home/xuser
sha256sum "$box" opt/wine/bin/wine opt/wine/bin/wineserver opt/wine/lib/wine/x86_64-windows/ntdll.dll
prefix="$r/home/xuser/.wine"
ls -l "$prefix/dosdevices"
for dll in ntdll.dll kernel32.dll kernelbase.dll wineboot.exe; do
    cmp "$prefix/drive_c/windows/system32/$dll" "opt/wine/lib/wine/x86_64-windows/$dll"
done
test "$(readlink -f "$prefix/dosdevices/w:")" = "$(readlink -f "$r/work")"
cd work
sha256sum stream.exe editor.exe note-expression-synth.vst3/Contents/x86_64-win/note-expression-synth.vst3
w='W:'
case "$4" in
    stream|editor) worker="$4.exe" ;;
    *) exit 2 ;;
esac
xlib=${5:-}
wineprefix="$prefix"
args=
set --
if [ "$worker" = editor.exe ]; then
    args=--manual
    native="$xlib"
    prefix="$r/usr"
    mkdir -p "$prefix/tmp" "$prefix/bin" "$prefix/share/X11/xkb/compiled"
    ln -s "$native/libayaorixkbcomp.so" "$prefix/bin/xkbcomp"
    export HOME="$prefix" TMPDIR="$prefix/tmp" DISPLAY=:0
    export XAUTHORITY="$prefix/.Xauthority"
    mkdir -p "$prefix/native-aliases"
    while read -r abi installed; do
        src="$native/$installed"
        [ -f "$src" ] && [ ! -w "$src" ]
        ln -s "$src" "$prefix/native-aliases/$abi"
    done < "$prefix/aliases.tsv"
    export LD_LIBRARY_PATH="$native:$prefix/native-aliases"
    export PATH="/system/bin"
    chmod 0700 "$TMPDIR"
    umask 077
    [ -s "$XAUTHORITY" ]
    "$native/libayaorixvfb.so" "$DISPLAY" -nolisten tcp -auth "$XAUTHORITY" -noreset -fbdir "$prefix/tmp" \
        -screen 0 640x480x24 -fp "$prefix/share/fonts/misc" >"$prefix/xserver.log" 2>&1 &
    xpid=$!
    trap 'kill "$xpid" 2>/dev/null || true' EXIT
    "$native/libayaorix11probe.so" || { cat "$prefix/xserver.log"; exit 1; }
    echo "server PID=$xpid"
    grep -E '^(Uid|CapEff):' "/proc/$xpid/status"
    grep -Eq '^CapEff:[[:space:]]+0+$' "/proc/$xpid/status"
    cat "$prefix/xserver.log"
    set -- "DISPLAY=:0" "XAUTHORITY=$XAUTHORITY" "LD_LIBRARY_PATH=$LD_LIBRARY_PATH" \
        "BOX64_LD_LIBRARY_PATH=$prefix/guestlibs" "FONTCONFIG_FILE=$prefix/etc/ayaori-fonts.conf"
fi
# Installed APK paths include '='. Give toybox a literal command first
# so it cannot consume a randomized native path as another NAME=VALUE.
/system/bin/toybox env -i HOME="$r/home/xuser" USER=xuser TMPDIR="$r/tmp" \
    PATH="$r/opt/wine/bin:$r/usr/bin:/system/bin" PREFIX="$r/usr" \
    PROTON_NO_NTSYNC=1 WINE_NO_DUPLICATE_EXPLORER=1 \
    BOX64_LOG=0 BOX64_NOBANNER=1 BOX64_DYNAREC=1 WINEPREFIX="$wineprefix" WINEARCH=win64 \
    WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree,mshtml=' WINEDEBUG=fixme-all \
    "$@" /system/bin/sh -c 'exec "$@"' launch "$box" "$r/opt/wine/bin/wine" "$w\\$worker" \
    "$w\\note-expression-synth.vst3" $args <&4 >&3 &
pid=$!
sleep 0.04
if [ -e "/proc/$pid/status" ]; then
    who box "$pid" || exit 1
else
    wait "$pid" || exit $?
    exit 1
fi
wait "$pid"
