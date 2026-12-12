#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
sha256sum -c <<'DIGEST'
dbd5c897cada1dabdf48cea01a0b28ce134f898d74f181e01aa1cb7cb479bc3a  windows.zip
5593adf02d807874fed7a734bdc90b9bbbdd85aae1f4403c38369f17799630dc  winlator.apk
DIGEST
mkdir -p evidence
unzip -q windows.zip -d control
(cd control && sha256sum --quiet -c SHA256SUMS)
grep -E '  (host.exe|notes.csv|note-expression-synth.vst3/)' control/SHA256SUMS | tr -d '\r' > evidence/inputs.sha256
mkdir guest
for part in rootfs rootfs_patches box64/box64-0.4.4; do
    unzip -p winlator.apk "assets/$part.tzst" | zstd -dq | tar --no-same-owner -xf - -C guest
done
# This release's archive stores Box64 without its executable bit. Its ELF
# interpreter and Wine's server path use the original app-private location.
chmod 755 guest/usr/local/bin/box64
readelf -l guest/usr/local/bin/box64 | grep interpreter
mkdir -p guest/{proc,dev,sys,work,out,data/data/com.winlator/files}
ln -s / guest/data/data/com.winlator/files/rootfs
chmod 1777 guest/tmp
cp -a control/{host.exe,notes.csv,note-expression-synth.vst3} guest/work/
(cd guest/work && sha256sum --quiet -c ../../evidence/inputs.sha256)
