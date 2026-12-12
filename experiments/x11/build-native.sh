#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
export NDK="${NDK:-${ANDROID_HOME:?set NDK or ANDROID_HOME}/ndk/27.2.12479018}"
grep -Fxq 'Pkg.Revision = 27.2.12479018' "$NDK/source.properties"
ndk="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
workspace="${AYAORI_BUILD_DIRECTORY:-$here/.build}"
out="${AYAORI_X11_STAGE:-$here/stage}"
mkdir -p "$workspace" "$out"
workspace="$(cd "$workspace" && pwd)"
out="$(cd "$out" && pwd)"
if [ "$workspace" != "$here" ]; then
    cp "$here"/{assemble-x11.py,fetch.sh,build-xcb.sh,build-xvfb.sh,packages.lock,dev.lock,graphics.lock,x11-probe.c,vulkan-probe.c} "$workspace/"
fi
cd "$workspace"
bash fetch.sh
JOBS="${JOBS:-4}" bash build-xcb.sh
JOBS="${JOBS:-4}" bash build-xvfb.sh
dep="$workspace/root-aarch64/data/data/com.termux/files/usr"
"$ndk/aarch64-linux-android26-clang" -O2 -Wall -Wextra -Werror -I"$dep/include" \
    x11-probe.c -L"$dep/lib" -Wl,-rpath-link,"$dep/lib" -lX11 -lXtst -o libayaorix11probe.so
if [[ ${AYAORI_VULKAN:-0} == 1 ]]; then
    "$ndk/aarch64-linux-android26-clang" -O2 -Wall -Wextra -Werror -I"$dep/include" \
        vulkan-probe.c -L"$dep/lib" -Wl,-rpath-link,"$dep/lib" -lX11 -ldl -o libayaorivkprobe.so
fi
# Strip only locally built debug sections. External pinned libraries are
# copied byte-for-byte, including the xkbcomp binary.
"$ndk/llvm-strip" --strip-debug build-xvfb/hw/vfb/Xvfb \
    build-xcb-{aarch64,x86_64}/src/.libs/libxcb.so libayaorix11probe.so
python3 assemble-x11.py > stage-manifest.txt
cp -a apk-stage/{assets,lib,guest} "$out/"
cat stage-manifest.txt
printf 'X11 native stage: %s\n' "$out"
