#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Runs under the installed APK UID. No root, chroot or capability grants.
set -eu
exec 3>&1 4<&0 1>&2
uid=$1
box=$3
who() {
    echo "$1 PID=$2"
    grep -E '^(Uid|Gid|CapEff):' "/proc/$2/status"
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
w='W:'
args=
plugin=note-expression-synth.vst3
overrides='winemenubuilder.exe=d;mscoree,mshtml='
screen=640x480
case "$4" in
    stream|editor|integrated)
        worker="$4.exe"
        if [ "$4" = integrated ]; then worker=editor.exe; args=--android-live; fi
        sha256sum stream.exe editor.exe note-expression-synth.vst3/Contents/x86_64-win/note-expression-synth.vst3 ;;
    dexed-window|dexed-live)
        worker=editor.exe
        args="--android-$4"
        plugin=Dexed.vst3
        screen=1024x768
        if [ ! -x "$5/libayaorivkprobe.so" ]; then
            overrides='winemenubuilder.exe=d;mscoree,mshtml,winevulkan='
        fi
        sha256sum editor.exe Dexed.vst3/Contents/x86_64-win/Dexed.vst3 ;;
    dexed|missing)
        worker=stream.exe
        args=--dexed
        plugin=Dexed.vst3
        if [ "$4" = missing ]; then plugin=not-installed.vst3; [ ! -e "$plugin" ] || exit 1; fi
        sha256sum stream.exe Dexed.vst3/Contents/x86_64-win/Dexed.vst3 ;;
    *) exit 2 ;;
esac
xlib=${5:-}
wineprefix="$prefix"
set --
if [ "$worker" = editor.exe ]; then
    if [ -z "$args" ]; then args=--android; fi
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
        -screen 0 "${screen}x24" -fp "$prefix/share/fonts/misc" >"$prefix/xserver.log" 2>&1 &
    xpid=$!
    trap 'kill "$xpid" 2>/dev/null || true' EXIT
    "$native/libayaorix11probe.so" || { cat "$prefix/xserver.log"; exit 1; }
    who server "$xpid"
    cat "$prefix/xserver.log"
    set -- "DISPLAY=:0" "XAUTHORITY=$XAUTHORITY" "LD_LIBRARY_PATH=$LD_LIBRARY_PATH" \
        "BOX64_LD_LIBRARY_PATH=$prefix/guestlibs" "FONTCONFIG_FILE=$prefix/etc/ayaori-fonts.conf"
    if [ -x "$native/libayaorivkprobe.so" ]; then
        # The app-private Termux loader needs an absolute path because
        # PackageManager randomizes nativeLibraryDir for each install.
        [ ! -w "$native/libvulkan_lvp.so" ] && [ -f "$native/libvulkan_lvp.so" ] || exit 1
        case "$native" in *[!A-Za-z0-9_./=+~-]*) exit 1;; esac
        icd="$prefix/ayaori-lvp.json"
        printf '{"file_format_version":"1.0.1","ICD":{"api_version":"1.4.363","library_arch":"64","library_path":"%s/libvulkan_lvp.so"}}\n' \
            "$native" > "$icd"
        export VK_DRIVER_FILES="$icd" VK_ICD_FILENAMES="$icd"
        export LP_NUM_THREADS=1 MESA_SHADER_CACHE_DISABLE=true XDG_RUNTIME_DIR="$TMPDIR"
        # This is diagnostic only: a missing CPU Vulkan device must not
        # prevent reporting how far the desktop and VST actually get.
        if "$native/libayaorivkprobe.so" "$native/libvulkan.so"; then
            set -- "$@" "VK_DRIVER_FILES=$icd" "VK_ICD_FILENAMES=$icd" \
                "LP_NUM_THREADS=1" "MESA_SHADER_CACHE_DISABLE=true" "XDG_RUNTIME_DIR=$TMPDIR" \
                "WINE_D3D_CONFIG=renderer=vulkan"
            echo VULKAN_RENDERER_REQUESTED
        else
            echo VULKAN_PROBE_FAILED
        fi
    fi
fi
# Installed APK paths include '='. Give toybox a literal command first
# so it cannot consume a randomized native path as another NAME=VALUE.
set -- /system/bin/toybox env -i HOME="$r/home/xuser" USER=xuser TMPDIR="$r/tmp" \
    PATH="$r/opt/wine/bin:$r/usr/bin:/system/bin" PREFIX="$r/usr" \
    PROTON_NO_NTSYNC=1 WINE_NO_DUPLICATE_EXPLORER=1 \
    BOX64_LOG=0 BOX64_NOBANNER=1 BOX64_DYNAREC=1 WINEPREFIX="$wineprefix" WINEARCH=win64 \
    "WINEDLLOVERRIDES=$overrides" \
    "$@"
"$@" WINEDEBUG=fixme-all /system/bin/sh -c 'exec "$@"' launch "$box" "$r/opt/wine/bin/wine" "$w\\$worker" \
    "$w\\$plugin" $args <&4 >&3 &
pid=$!
trap 'exit 143' TERM
if [ "$worker" = editor.exe ]; then
    trap 'kill "$pid" 2>/dev/null || true; kill "$xpid" 2>/dev/null || true' EXIT
else
    trap 'kill "$pid" 2>/dev/null || true' EXIT
fi
sleep 0.04
if [ -e "/proc/$pid/status" ]; then
    who box "$pid" || exit 1
else
    wait "$pid" || exit $?
    exit 1
fi
if [ "$worker" = editor.exe ]; then
    # Launch the editor FIRST. An explorer instance started alone can
    # shut down its desktop and Wine server before the next process opens.
    # Wait until main() has joined the server, before COM or GUI calls.
    count=0
    while [ ! -f editor.waiting ] && [ "$count" -lt 240 ]; do
        if ! kill -0 "$pid" 2>/dev/null; then echo "EDITOR_EXIT before readiness"; exit 1; fi
        count=$((count+1))
        sleep 2
    done
    [ -f editor.waiting ] || { echo "EDITOR_WAIT_TIMEOUT"; exit 1; }
    echo WINE_CLIENT_JOINED
    cmp "$wineprefix/drive_c/windows/system32/explorer.exe" \
        "$r/opt/wine/lib/wine/x86_64-windows/explorer.exe"
    sha256sum "$wineprefix/drive_c/windows/system32/explorer.exe" "$native/libfontconfig.so"
    desklog="$prefix/desktop.log"
    "$@" WINEDEBUG=fixme-all,+explorer,+seh /system/bin/sh -c 'exec "$@"' launch \
        "$box" "$r/opt/wine/bin/wine" 'C:\windows\system32\explorer.exe' \
        "/desktop=Default,$screen,x11" </dev/null >"$desklog" 2>&1 &
    desktop=$!
    trap 'kill "$pid" 2>/dev/null || true; kill "$desktop" 2>/dev/null || true; kill "$xpid" 2>/dev/null || true' EXIT
    sleep 1
    who desktop "$desktop" || { tail -30 "$desklog"; exit 1; }
    count=0
    while [ "$count" -lt 360 ]; do
        if grep -Fq 'desktop message loop starting' "$desklog"; then
            break
        fi
        if ! kill -0 "$desktop" 2>/dev/null; then
            echo "WINE_DESKTOP_EXIT"
            tail -30 "$desklog"
            exit 1
        fi
        count=$((count+1))
        sleep 2
    done
    grep -Ei 'EXCEPTION_ACCESS_VIOLATION|dispatch_exception code=c0000005|:err:|:warn:|desktop message loop' "$desklog" |
        tail -24 || true
    tail -18 "$desklog"
    if ! kill -0 "$desktop" 2>/dev/null || ! grep -Fq 'desktop message loop starting' "$desklog"; then
        echo "WINE_DESKTOP_EXIT before readiness"; exit 1
    fi
    # A previous Bionic run printed C0000005 as the HWND and stalled
    # inside GetDesktopWindow for forty minutes. A trace of the loop is
    # not proof it received any real desktop window messages.
    if grep -Eiq 'desktop message loop starting on hwnd (0x)?0*(c0000005|0)([^[:xdigit:]]|$)' "$desklog" ||
       ! grep -Fq 'desktop_wnd_proc got msg' "$desklog"; then
        echo "WINE_DESKTOP_INVALID"
        exit 1
    fi
    echo "WINE_DESKTOP_READY"
    printf 'ready\n' > desktop.ready
    count=0
    while [ ! -f desktop.joined ] && [ "$count" -lt 120 ]; do
        if ! kill -0 "$pid" 2>/dev/null; then echo "EDITOR_EXIT on desktop join"; exit 1; fi
        if ! kill -0 "$desktop" 2>/dev/null; then echo "WINE_DESKTOP_EXIT on join"; tail -24 "$desklog"; exit 1; fi
        count=$((count+1))
        sleep 2
    done
    if [ ! -f desktop.joined ]; then
        echo "WINE_DESKTOP_JOIN_TIMEOUT"
        tail -24 "$desklog"
        exit 1
    fi
    status=0
    wait "$pid" || status=$?
    trap 'kill "$desktop" 2>/dev/null || true; kill "$xpid" 2>/dev/null || true' EXIT
    if ! kill -0 "$desktop" 2>/dev/null; then
        echo "WINE_DESKTOP_EXIT at worker completion"
        tail -8 "$desklog"
    fi
    exit "$status"
fi
status=0
wait "$pid" || status=$?
trap - EXIT
echo "STREAM_EXIT pid=$pid status=$status"
exit "$status"
