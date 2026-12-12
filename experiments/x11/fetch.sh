#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p downloads root-aarch64 root-x86_64
fetch() {
    local f="downloads/$3"
    local fs="downloads/$3.partial"
    if ! printf '%s  %s\n' "$1" "$f" | sha256sum --status -c -; then
        for attempt in 1 2 3; do
            curl -fsSL --max-time 180 --continue-at - -o "$fs" "$2" && break
        done
        printf '%s  %s\n' "$1" "$fs" | sha256sum -c -
        mv "$fs" "$f"
    fi
}
while read -r sha url arch pkg name; do
    fetch "$sha" "$url" "$name"
    dpkg-deb -x "downloads/$name" "root-$arch"
done < packages.lock
if [[ ${AYAORI_VULKAN:-0} == 1 ]]; then
    while read -r sha url arch pkg name; do
        test "$arch" = aarch64
        fetch "$sha" "$url" "$name"
        dpkg-deb -x "downloads/$name" "root-$arch"
    done < graphics.lock
fi
while read -r sha url name pkg; do
    fetch "$sha" "$url" "$name"
    dpkg-deb -x "downloads/$name" root-aarch64
done < dev.lock
fetch c8609f9cdafde14de7ec7cb406dac9507add1d536df8d3c3e3d3d9c1cd864066 \
    https://xorg.freedesktop.org/archive/individual/xserver/xorg-server-21.1.26.tar.xz xorg-server-21.1.26.tar.xz
fetch 599ebf9996710fea71622e6e184f3a8ad5b43d0e5fa8c4e407123c88a59a6d55 \
    https://xorg.freedesktop.org/archive/individual/lib/libxcb-1.17.0.tar.xz libxcb-1.17.0.tar.xz
