#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Source this file. No sudo, no foreign host executables, no CI artifact upload.
ayaori_prepare_arm_tools() (
    set -euo pipefail
    cache="${AYAORI_ARM_TOOLS_DIR:-$PWD/.ayaori-arm-tools}"
    mkdir -p "$cache"
    cache="$(cd "$cache" && pwd)"
    ndk="$cache/android-ndk-r27c"
    prefix=android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64
    prebuilt="$cache/$prefix"
    zip="${AYAORI_NDK_ZIP:-$cache/android-ndk-r27c-linux.zip}"
    expected=59c2f6dc96743b5daf5d1626684640b20a6bd2b1d85b13156b90333741bad5cc
    if ! printf '%s  %s\n' "$expected" "$zip" | sha256sum --status -c -; then
        if [ -n "${AYAORI_NDK_ZIP:-}" ]; then
            echo "Supplied NDK ZIP does not match r27c SHA-256"; exit 1
        fi
        curl -fLSs --retry 2 --max-time 360 -o "$zip.partial" \
             https://dl.google.com/android/repository/android-ndk-r27c-linux.zip
        printf '%s  %s\n' "$expected" "$zip.partial" | sha256sum -c -
        mv "$zip.partial" "$zip"
    fi
    if [ ! -f "$prebuilt/sysroot/usr/lib/aarch64-linux-android/26/crtbegin_dynamic.o" ] ||
       [ ! -f "$prebuilt/lib/clang/18/lib/linux/libclang_rt.builtins-x86_64-android.a" ]; then
        unzip -oq "$zip" 'android-ndk-r27c/source.properties' "$prefix/sysroot/*" \
            "$prefix/lib/clang/18/*" -d "$cache"
    fi
    grep -Fxq 'Pkg.Revision = 27.2.12479018' "$ndk/source.properties"
    host_libs=""
    if [ -n "${AYAORI_LLVM_BIN:-}" ]; then
        llvm="${AYAORI_LLVM_BIN}"
    elif command -v clang-18 >/dev/null && [ -x /usr/lib/llvm-18/bin/ld.lld ] &&
         [ -x /usr/lib/llvm-18/bin/llvm-strip ]; then
        llvm=/usr/lib/llvm-18/bin
    else
        # Ubuntu Noble package signatures are managed by the runner's APT
        # keyring; download/extract only, never install or run maintainer scripts.
        aptroot="$cache/ubuntu-llvm"
        mkdir -p "$aptroot/debs"
        cd "$aptroot/debs"
        apt-get download clang-18 llvm-18 lld-18 libllvm18 libclang-cpp18 libclang1-18 \
            libclang-common-18-dev llvm-18-linker-tools llvm-18-runtime libz3-4
        for deb in ./*.deb; do dpkg-deb -x "$deb" "$aptroot"; done
        llvm="$aptroot/usr/lib/llvm-18/bin"
        host_libs="$aptroot/usr/lib/$(uname -m)-linux-gnu"
    fi
    mkdir -p "$prebuilt/bin"
    cat > "$prebuilt/bin/native-llvm-dispatch" <<EOF
#!/bin/bash
set -e
if [ -n '$host_libs' ]; then
    export LD_LIBRARY_PATH='$host_libs'\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH}
fi
case "\${0##*/}" in
  aarch64-linux-android26-clang) target=aarch64-linux-android26 ;;
  x86_64-linux-android26-clang) target=x86_64-linux-android26 ;;
  llvm-ar|llvm-ranlib|llvm-strip|ld.lld) exec '$llvm'/\${0##*/} "\$@" ;;
  *) exit 2 ;;
esac
# Ubuntu clang defaults to libgcc; Android r27c ships compiler-rt and libunwind.
exec '$llvm/clang' --rtlib=compiler-rt --unwindlib=libunwind --target="\$target" --sysroot='$prebuilt/sysroot' \
   -resource-dir='$prebuilt/lib/clang/18' -L"$prebuilt/lib/clang/18/lib/linux/\${target%%-*}" --ld-path='$llvm/ld.lld' "\$@"
EOF
    chmod 0755 "$prebuilt/bin/native-llvm-dispatch"
    for cmd in aarch64-linux-android26-clang x86_64-linux-android26-clang llvm-ar llvm-ranlib llvm-strip ld.lld; do
        ln -sfn native-llvm-dispatch "$prebuilt/bin/$cmd"
    done
    printf '%s\n' 'int main(void) { return 0; }' > "$cache/toolchain-probe.c"
    for arch in aarch64 x86_64; do
        "$prebuilt/bin/$arch-linux-android26-clang" -Wall -Werror "$cache/toolchain-probe.c" \
            -o "$cache/probe-$arch"
        case "$arch" in
            aarch64) readelf -h "$cache/probe-$arch" | grep -E 'Machine:.*AArch64' ;;
            x86_64) readelf -h "$cache/probe-$arch" | grep -E 'Machine:.*X86-64' ;;
        esac
        readelf -l "$cache/probe-$arch" | grep -F '/system/bin/linker64'
    done
    "$prebuilt/bin/llvm-ar" --version | head -1
    "$prebuilt/bin/llvm-ranlib" --version | head -1
    "$prebuilt/bin/llvm-strip" --version | head -1
    printf '%s\n' "$ndk" > "$cache/NDK.path"
)

AYAORI_ARM_TOOLS_DIR="${AYAORI_ARM_TOOLS_DIR:-$PWD/.ayaori-arm-tools}"
# Run directly, not as the test of if: Bash otherwise disables errexit
# for all commands in the function body, including integrity checks.
ayaori_prepare_arm_tools
ayaori_tools_status=$?
if [ "$ayaori_tools_status" -ne 0 ]; then
    echo "Could not prepare native LLVM with verified Android r27c sysroot" >&2
    return "$ayaori_tools_status" 2>/dev/null || exit "$ayaori_tools_status"
fi
NDK="$(cat "$AYAORI_ARM_TOOLS_DIR/NDK.path")"
export NDK
# libtool separately inspects LD, not clang's --ld-path. The runner's
# native GNU ld does not target x86-64 on ARM64. Use lld for both ABIs.
export LD="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/ld.lld"
"$LD" -m elf_x86_64 --help | grep ': supported targets:.* elf'
unset -f ayaori_prepare_arm_tools
unset ayaori_tools_status
