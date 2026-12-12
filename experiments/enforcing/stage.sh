#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Assemble privately; no runtime or combined APK is uploaded.
set -euo pipefail
mkdir -p evidence
if [[ ${DEXED:-false} == true ]]; then
    python3 -B experiments/live/dexed.py fetch instrument
fi
# Unmodified upstream Android builds, not the GameNative GUI or its preload shims.
curl -fsSL --retry 3 https://github.com/GameNative/proton-wine/releases/download/proton-11.0-3-20261208/proton-11.0-3-x86_64.wcp -o android-x86.wcp
curl -fsSL --retry 3 https://raw.githubusercontent.com/utkarshdalal/GameNative/b4854de669932a1f3bd769c5604389cf614d6d4a/app/src/main/assets/box86_64/box64-0.4.2-bionic.tzst -o android-box.tzst
curl -fsSL --retry 3 https://dl.google.com/android/repository/build-tools_r35_linux.zip -o tools.zip
python3 - <<'PY'
from pathlib import Path
import hashlib,shutil,zipfile,subprocess,tarfile,os
dexed=os.environ.get('DEXED')=='true'
dexed_window=os.environ.get('DEXED_WINDOW')=='true'
if dexed_window and not dexed: raise RuntimeError('invalid instrument profile')
def verify(name,want):
    with open(name,'rb') as f:
        h=hashlib.sha256()
        for block in iter(lambda:f.read(1024*1024),b''): h.update(block)
    if h.hexdigest()!=want: raise RuntimeError('invalid SHA256: '+name)
if not dexed: verify('windows.zip','dbd5c897cada1dabdf48cea01a0b28ce134f898d74f181e01aa1cb7cb479bc3a')
verify('android-x86.wcp','df380ebcc0baff0b2dff5734b450b68dc28342058b40671b73b39c08895a5e6d')
verify('android-box.tzst','fcd10730ff899bad829a5e91780d8aae6350a7e152069ff2c90e93922ecad192')
verify('tools.zip','bd3a4966912eb8b30ed0d00b0cda6b6543b949d5ffe00bea54c04c81e1561d88')
if not dexed:
    with zipfile.ZipFile("windows.zip") as z: z.extractall("control")
    for line in Path('control/SHA256SUMS').read_text().splitlines():
        digest,name=line.split("  ",1);verify('control/'+name,digest)
Path('guest').mkdir()
with zipfile.ZipFile("tools.zip") as z:
    Path('signer.jar').write_bytes(z.read('android-15/lib/apksigner.jar'))
Path('guest/opt/wine').mkdir(parents=True)
subprocess.run(['tar','--zstd','-xf','android-box.tzst','-C','guest','./usr/bin/box64'],check=True)
subprocess.run(['tar','--zstd','-xf','android-x86.wcp','-C','guest/opt/wine','bin/','lib/','share/'],check=True)
# The release's .wine template is not a self-contained prefix. The
# Android application supplies its matching PE files at first launch.
with open('prefixPack.txz','wb') as out:
    subprocess.run(['tar','--zstd','-xOf','android-x86.wcp','prefixPack.txz'],stdout=out,check=True)
verify('prefixPack.txz','d8d1d8af905af40ae7f37114de1cf87575f88827fd8e2780cd2f92d7852a8ed0')
prefix=Path('guest/home/xuser/.wine')
prefix.mkdir(parents=True)
# Reject unexpected entries; never install the upstream z: -> / link.
links={}
with tarfile.open('prefixPack.txz','r:xz') as pack:
    for m in pack:
        rel=Path(m.name).relative_to('.wine')
        if '..' in rel.parts or any(c in m.name for c in '\r\n\t'):
            raise ValueError('bad prefix path')
        dest=prefix/rel
        if m.issym():
            links[str(rel)]=m.linkname
        elif m.isdir():
            dest.mkdir(parents=True,exist_ok=True)
        elif m.isfile():
            dest.parent.mkdir(parents=True,exist_ok=True)
            with pack.extractfile(m) as src, dest.open('xb') as dst:
                shutil.copyfileobj(src,dst)
        else:
            raise ValueError('unexpected prefix entry')
if links!={'dosdevices/c:':'../drive_c','dosdevices/z:':'/'}:
    raise ValueError('unexpected drive links')
Path('guest/work').mkdir()
for name,target in {'c:':'../drive_c','w:':'../../../../work','z:':'../../../..'}.items():
    (prefix/'dosdevices'/name).symlink_to(target)

if dexed:
    host='editor.exe' if dexed_window else 'stream.exe'
    shutil.copyfile('workers/'+host,'guest/work/'+host)
    shutil.copytree('instrument/Dexed.vst3','guest/work/Dexed.vst3')
    shutil.copyfile('instrument/LICENSE','guest/work/Dexed-LICENSE')
else:
    for f in ('stream.exe','editor.exe'): shutil.copyfile('workers/'+f,'guest/work/'+f)
    shutil.copytree('control/note-expression-synth.vst3','guest/work/note-expression-synth.vst3')
if not dexed or dexed_window:
    usr=Path('guest/usr')
    shutil.copytree('stage/guest',usr/'guestlibs')
    shutil.copyfile('stage/assets/aliases.tsv',usr/'aliases.tsv')
    with zipfile.ZipFile("stage/assets/x11-data.zip") as x:
        for name in x.namelist():
            if '..' in Path(name).parts or Path(name).is_absolute():
                raise ValueError('bad X11 resource')
            x.extract(name,usr)
PY
if [[ ${DEXED:-false} == true ]]; then
    host=stream.exe
    if [[ ${DEXED_WINDOW:-false} == true ]]; then host=editor.exe; fi
    (cd guest/work; sha256sum "$host" Dexed.vst3/Contents/x86_64-win/Dexed.vst3) | tee evidence/workers.sha256
    fixture=instrument/Dexed.vst3/Contents/x86_64-win/Dexed.vst3
else
    (cd guest/work; sha256sum stream.exe editor.exe note-expression-synth.vst3/Contents/x86_64-win/note-expression-synth.vst3) | tee evidence/workers.sha256
    fixture=windows.zip
fi
sha256sum android-box.tzst android-x86.wcp prefixPack.txz "$fixture" guest/usr/bin/box64 \
    guest/opt/wine/bin/wine guest/opt/wine/bin/wineserver \
    guest/opt/wine/lib/wine/x86_64-windows/ntdll.dll | tee evidence/runtime.sha256
python3 experiments/enforcing/pack.py
keytool -genkeypair -keystore test.p12 -alias lab -keyalg RSA -keysize 2048 -validity 2 -dname CN=Lab -storepass disposable
java -jar signer.jar sign --ks test.p12 --ks-pass pass:disposable --out test.apk unsigned.apk
java -jar signer.jar verify test.apk
