#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
cd "$(dirname "$0")"
readonly here="$PWD"
readonly target='/data/data/dev.ayaoriqa/files/rootfs/usr'
readonly depPrefix='/data/data/com.termux/files/usr'
readonly ndk="${NDK:-$here/../vertexa-android-sdk/android-ndk-r27c}/toolchains/llvm/prebuilt/linux-x86_64/bin"
readonly source=libxcb-1.17.0
printf '%s  %s\n' 599ebf9996710fea71622e6e184f3a8ad5b43d0e5fa8c4e407123c88a59a6d55 "downloads/$source.tar.xz" | sha256sum -c -
mkdir -p src-xcb
if [ ! -e "src-xcb/$source/configure" ]; then tar -C src-xcb -xf "downloads/$source.tar.xz"; fi
# Use the same path substitution as Termux's official recipe, pointing
# exclusively into this test application's private rootfs.
test "$(grep -c '"/tmp/\.X11-unix/X"' "src-xcb/$source/src/xcb_util.c")" = 1 ||
  test "$(grep -Fc "\"$target/tmp/.X11-unix/X\"" "src-xcb/$source/src/xcb_util.c")" = 1
sed -i "s|\"/tmp/.X11-unix/X\"|\"$target/tmp/.X11-unix/X\"|" "src-xcb/$source/src/xcb_util.c"
for arch in aarch64 x86_64; do
    mkdir -p "build-xcb-$arch"
    android="$here/root-$arch"
    # xcb-proto is architecture-neutral.
    export PKG_CONFIG_LIBDIR="$android$depPrefix/lib/pkgconfig:$here/root-aarch64$depPrefix/share/pkgconfig"
    export PKG_CONFIG_SYSROOT_DIR="$android"
    # xcb-proto.pc uses pc_sysrootdir for XML and Python paths; place that
    # architecture-neutral data in the target prefix before configuring.
    mkdir -p "$android$depPrefix/share" "$android$depPrefix/lib"
    if [ "$arch" != aarch64 ]; then
        cp -a "$here/root-aarch64$depPrefix/share/xcb" "$android$depPrefix/share/"
        cp -a "$here/root-aarch64$depPrefix/lib/python3.14" "$android$depPrefix/lib/"
    fi
    host="$arch-linux-android"
    (cd "build-xcb-$arch"; CC="$ndk/${host}26-clang" AR="$ndk/llvm-ar"         RANLIB="$ndk/llvm-ranlib" STRIP="$ndk/llvm-strip"         CPPFLAGS="-I$android$depPrefix/include" LDFLAGS="-L$android$depPrefix/lib"         ../src-xcb/"$source"/configure --host="$host" --prefix="$target"         --enable-shared --disable-static --disable-devel-docs &&
        make -j"${JOBS:-4}")
    test -e "build-xcb-$arch/src/.libs/libxcb.so"
    file "build-xcb-$arch/src/.libs/libxcb.so"
done
