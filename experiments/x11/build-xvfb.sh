#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
cd "$(dirname "$0")"
readonly here="$PWD"
readonly target='/data/data/dev.ayaoriqa/files/rootfs/usr'
readonly depPrefix='/data/data/com.termux/files/usr'
readonly ndk="${NDK:-$here/../vertexa-android-sdk/android-ndk-r27c}/toolchains/llvm/prebuilt/linux-x86_64/bin"
readonly source=xorg-server-21.1.26 android="$here/root-aarch64"
printf '%s  %s\n' c8609f9cdafde14de7ec7cb406dac9507add1d536df8d3c3e3d3d9c1cd864066 "downloads/$source.tar.xz" | sha256sum -c -
mkdir -p src-xvfb build-xvfb xtrans-include/X11
if [ ! -e "src-xvfb/$source/configure" ]; then tar -C src-xvfb -xf "downloads/$source.tar.xz"; fi
cp -a "$android$depPrefix/include/X11/Xtrans" xtrans-include/X11/
# Restore compiled paths to this application's private storage; these
# are build-time constants, not runtime host path rewriting.
find xtrans-include -name '*.c' -exec sed -i "s|$depPrefix|$target|g" {} +
# Select private directories. Preserve all stock privilege checks and
# use Android's installed system shell when Xvfb invokes xkbcomp.
sed -i "s|^#define LOCK_DIR \"/tmp\"|#define LOCK_DIR \"$target/tmp\"|;s|execl(\"/bin/sh\"|execl(\"/system/bin/sh\"|g"     "src-xvfb/$source/os/utils.c"
# Android untrusted_app cannot hard-link app_data_file, even in this
# application's private directory. Use an atomic, fail-closed PID lock:
# reject all pre-existing entries, even stale ones. Never follow symlinks
# or remove someone else's lock. Upstream UnlockServer handles normal exit.
python3 - "src-xvfb/$source/os/utils.c" <<'PY'
from pathlib import Path
import sys
p=Path(sys.argv[1])
s=p.read_text()
if '/* Ayaori: private PID lock */' not in s:
    a=s.index('    char tmp[PATH_MAX], pid_str[12];')
    b=s.index('    StillLocking = FALSE;',a)
    assert 'link(tmp, LockFile)' in s[a:b]
    p.write_text(s[:a]+r"""
    /* Ayaori: private PID lock */
    char pid_str[12];
    int lfd, n;
    if (nolock || NoListenAll)
        return;
    StillLocking = TRUE;
    n = snprintf(LockFile, sizeof(LockFile), LOCK_DIR LOCK_PREFIX "%d" LOCK_SUFFIX, atoi(display));
    if (n < 0 || (size_t)n >= sizeof(LockFile))
        FatalError("Invalid private display lock path\n");
    lfd = open(LockFile, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lfd < 0)
        FatalError("Cannot acquire private display lock: %s\n", strerror(errno));
    if (snprintf(pid_str, sizeof(pid_str), "%10lu\n", (unsigned long)getpid()) != 11 ||
        write(lfd, pid_str, 11) != 11 || close(lfd) != 0)
        FatalError("Could not write private display lock\n");
"""+s[b:])
PY
# Bionic provides pthread in libc, not libpthread. The distro .la metadata
# requests the Linux compatibility linker alias; omit it in this NDK build.
sed -i "s/ -lpthread//g" "$android$depPrefix/lib/libxshmfence.la"
export PKG_CONFIG_LIBDIR="$android$depPrefix/lib/pkgconfig:$android$depPrefix/share/pkgconfig"
export PKG_CONFIG_SYSROOT_DIR="$android"
cd build-xvfb
CC="$ndk/aarch64-linux-android26-clang" AR="$ndk/llvm-ar"     RANLIB="$ndk/llvm-ranlib" STRIP="$ndk/llvm-strip"     CPPFLAGS="-I$here/xtrans-include -I$android$depPrefix/include -DFNDELAY=O_NDELAY"     LDFLAGS="-L$android$depPrefix/lib -Wl,-rpath-link,$android$depPrefix/lib"     ../src-xvfb/"$source"/configure     --host=aarch64-linux-android --prefix="$target"     --disable-glx --disable-glamor --disable-dri --disable-dri2 --disable-dri3     --disable-xorg --disable-xnest --disable-kdrive --disable-xephyr     --disable-docs --disable-devel-docs     --disable-mitshm --disable-xf86bigfont --disable-systemd-logind --disable-config-udev     --disable-xwin --disable-linux-acpi --disable-linux-apm     --disable-xdmcp --disable-dpms --disable-libdrm --disable-pciaccess     --enable-xvfb --enable-record --enable-composite --enable-xv --enable-present     --with-sha1=libmd --with-fontrootdir="$target/share/fonts"     --with-xkb-path="$target/share/X11/xkb" --with-xkb-bin-directory="$target/bin"
make -j"${JOBS:-6}" > make.log 2>&1 || { tail -70 make.log; exit 1; }
file hw/vfb/Xvfb
readelf -d hw/vfb/Xvfb | grep -E 'NEEDED|RUNPATH'
strings hw/vfb/Xvfb | grep -F "$target/tmp/.X11-unix/X"
