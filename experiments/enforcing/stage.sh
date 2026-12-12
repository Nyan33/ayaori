#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Assemble privately; no runtime or combined APK is uploaded.
set -euo pipefail
mkdir -p evidence
curl -fsSL --retry 3 https://github.com/brunodev85/winlator/releases/download/v11.3.0/Winlator_11.3.apk -o winlator.apk
curl -fsSL --retry 3 https://dl.google.com/android/repository/build-tools_r35_linux.zip -o tools.zip
python3 - <<'PY'
from pathlib import Path
import hashlib,shutil,zipfile,subprocess
def verify(name,want):
    with open(name,'rb') as f:
        h=hashlib.sha256()
        for block in iter(lambda:f.read(1024*1024),b''): h.update(block)
    if h.hexdigest()!=want: raise RuntimeError('invalid SHA256: '+name)
verify('windows.zip','dbd5c897cada1dabdf48cea01a0b28ce134f898d74f181e01aa1cb7cb479bc3a')
verify('winlator.apk','5593adf02d807874fed7a734bdc90b9bbbdd85aae1f4403c38369f17799630dc')
verify('tools.zip','bd3a4966912eb8b30ed0d00b0cda6b6543b949d5ffe00bea54c04c81e1561d88')
with zipfile.ZipFile("windows.zip") as z: z.extractall("control")
for line in Path('control/SHA256SUMS').read_text().splitlines():
    digest,name=line.split("  ",1);verify('control/'+name,digest)
Path('guest').mkdir()
with zipfile.ZipFile("tools.zip") as z:
    Path('signer.jar').write_bytes(z.read('android-15/lib/apksigner.jar'))
with zipfile.ZipFile("winlator.apk") as z:
    for part in ('rootfs','rootfs_patches','box64/box64-0.4.4'):
        Path('part.zst').write_bytes(z.read('assets/'+part+'.tzst'))
        if shutil.which('zstd'):
            with open('part.tar','wb') as raw:
                subprocess.run(['zstd','-dq','-c','part.zst'],stdout=raw,check=True)
            subprocess.run(['tar','-xf','part.tar','-C','guest'],check=True)
        else:
            subprocess.run(['tar','-xf','part.zst','-C','guest'],check=True)
        Path('part.zst').unlink()
        Path('part.tar').unlink(missing_ok=True)
Path('guest/work').mkdir()
for f in ('host.exe','notes.csv'): shutil.copyfile('control/'+f,'guest/work/'+f)
shutil.copytree('control/note-expression-synth.vst3','guest/work/note-expression-synth.vst3')
PY
python3 experiments/enforcing/pack.py
keytool -genkeypair -keystore test.p12 -alias lab -keyalg RSA -keysize 2048 -validity 2 -dname CN=Lab -storepass disposable
java -jar signer.jar sign --ks test.p12 --ks-pass pass:disposable --out test.apk unsigned.apk
java -jar signer.jar verify test.apk
