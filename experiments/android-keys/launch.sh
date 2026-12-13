#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Signed, fixed invocation. No user paths, arbitrary commands or external files.
set -eu
exec 3>&1 4<&0 1>&2
uid=$1
box=$2
r=$3
[ -x "$box" ] && [ ! -w "$box" ] || exit 1
[ "$(readlink -f "$r")" = "$(pwd -P)" ] || exit 1
case "$r" in /data/user/*/dev.ayaorikeys/files/rootfs|/data/data/dev.ayaorikeys/files/rootfs) :;; *) exit 1;; esac
# The Activity inspects itself, and the shell inspects its own credentials.
# Some Android kernels omit /proc/<parent>/status for another process.
owner() {
    printf '%s\n' "$1" | grep -Eq "^Uid:[[:space:]]+$uid[[:space:]]+$uid[[:space:]]+$uid[[:space:]]+$uid$"
    printf '%s\n' "$1" | grep -Eq '^CapEff:[[:space:]]+0+$'
}
status="$(while IFS= read -r line; do
    case "$line" in Uid:*|CapEff:*) printf '%s\n' "$line";; esac
done < /proc/self/status)"
owner "$status"
context="$(cat /proc/self/attr/current)"
case "$context" in u:r:untrusted_app:s0:*) :;; *) exit 1;; esac
echo "KEYS_LAUNCHER pid=$$ uid=$uid cap=0 context=$context"
umask 077
mkdir -p tmp usr/tmp home/xuser
prefix="$r/home/xuser/.wine"
for dll in ntdll.dll kernel32.dll kernelbase.dll wineboot.exe; do
    cmp "$prefix/drive_c/windows/system32/$dll" "opt/wine/lib/wine/x86_64-windows/$dll"
done
test "$(readlink -f "$prefix/dosdevices/w:")" = "$(readlink -f "$r/work")"
test "$(readlink -f "$prefix/dosdevices/z:")" = "$(readlink -f "$r")"
test "$(readlink -f "$prefix/dosdevices/c:")" = "$(readlink -f "$prefix/drive_c")"
cd work
# One Box64/Wine child, one Dexed, one binary AYK1 connection. stdout
# carries only packets, not the output of this shell or plug-in banners.
/system/bin/toybox env -i HOME="$r/home/xuser" USER=xuser TMPDIR="$r/tmp" \
    PATH="$r/opt/wine/bin:$r/usr/bin:/system/bin" PREFIX="$r/usr" \
    PROTON_NO_NTSYNC=1 WINE_NO_DUPLICATE_EXPLORER=1 \
    BOX64_LOG=0 BOX64_NOBANNER=1 BOX64_DYNAREC=1 WINEPREFIX="$prefix" WINEARCH=win64 \
    'WINEDLLOVERRIDES=winemenubuilder.exe=d;mscoree,mshtml=' WINEDEBUG=fixme-all \
    /system/bin/sh -c 'exec "$@"' launch "$box" "$r/opt/wine/bin/wine" \
    'W:\keys.exe' 'W:\Dexed.vst3' <&4 >&3 &
pid=$!
trap 'exit 143' TERM
trap 'kill "$pid" 2>/dev/null || true' EXIT
sleep 0.04
if [ ! -e "/proc/$pid/status" ]; then
    wait "$pid" || exit $?
    exit 1
fi
owner "$(grep -E '^(Uid|CapEff):' "/proc/$pid/status")"
echo "KEYS_BOX pid=$pid uid=$uid cap=0"
result=0
wait "$pid" || result=$?
trap - EXIT
echo "KEYS_EXIT pid=$pid status=$result"
exit "$result"
