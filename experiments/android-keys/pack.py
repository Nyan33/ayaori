#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Private lab only: reuse the immutable GameNative + Dexed fixtures from
the signed physical lab. Never publish the assembled APK, payload or keys."""
import hashlib
import io
import struct
import sys
import zipfile
from pathlib import Path

BASES={
    '9dbc45650711821d42ff0d8d41152992e56f3e98a2e7ccce999fa5a04ab72de5',
    'fc5ae3e089d15d05e9367fc9308a837997a0983b300a4a153a18560f13334207',
}
BOX='lib/arm64-v8a/libayaoribox.so'
DEX='work/Dexed.vst3/Contents/x86_64-win/Dexed.vst3'
CRITICAL={
    'box64':'d0e7170fa6a8a2e2609e4e6a84b1ce19fbe39f843ae1e84d91e43e0a6f190883',
    DEX:'1bba6da0ed613c990d2233b62afea93de5c46f197a78c3bbaf01d881a5508378',
    'opt/wine/bin/wineserver':'c8caa1ea43bab9871c2e6bd129b0bba7f598d291c86ac787c3f6bbfd96e5b569',
    'opt/wine/lib/wine/x86_64-unix/wine':'d7533c966dee949a96a922679b3eea56f1705938ff04ce6289783a237a42c366',
    'opt/wine/lib/wine/x86_64-windows/ntdll.dll':'393d91d1c61013b96f43d2bb16ab121974a972c0c8b0df74754114cce6a6d366',
    'permissions.tsv':'7c872242e04fedfd8c0c23b084e2e39dec59acb04a8bb90ee8394b557ee69cb1',
}
def sha(data):
    return hashlib.sha256(data).hexdigest()

def check(flag,why):
    if not flag:
        raise ValueError(why)

def assemble(source,exe,target):
    # Verify before parsing the input as a ZIP. There is no untrusted binary
    # selector on the phone or arbitrary plug-in discovery in this experiment.
    check(sha(source.read_bytes()) in BASES,'unexpected physical lab APK')
    worker=exe.read_bytes()
    pe=struct.unpack_from('<I',worker,60)[0]
    check(worker[:2]==b'MZ' and worker[pe:pe+6]==b'PE\0\0\x64\x86','expected x64 Windows worker')
    with zipfile.ZipFile(source) as original:
        box=original.read(BOX)
        check(sha(box)==CRITICAL['box64'],'wrong Bionic runtime')
        modes=original.read('assets/guest-modes.txt')
        old=io.BytesIO(original.read('assets/payload.zip'))
    new=io.BytesIO()
    seen={'box64'}
    with zipfile.ZipFile(old) as past,zipfile.ZipFile(new,'w',zipfile.ZIP_DEFLATED,compresslevel=1) as lab:
        for info in past.infolist():
            name=info.filename
            # No X server, X libraries, hard-coded old app paths or editor.
            if name.startswith('usr/') or name=='work/editor.exe':
                continue
            check(not name.startswith('/') and '..' not in Path(name).parts,'unexpected path')
            check(name.startswith(('opt/wine/','work/Dexed','home/xuser/')) or name=='permissions.tsv',
                  'unexpected asset: '+name)
            data=past.read(info)
            if name in CRITICAL:
                check(sha(data)==CRITICAL[name],'wrong input: '+name)
                seen.add(name)
            check(b'dev.ayaoriqa' not in data,'old private path: '+name)
            check(data[:4]!=b'\x7fELF' or data[18:20]!=b'\xb7\0','native outside PackageManager')
            lab.writestr(info,data,compresslevel=1)
        lab.writestr('work/keys.exe',worker)
    check(seen==set(CRITICAL),'missing input')
    critical={**CRITICAL,'work/keys.exe':sha(worker)}
    manifest=''.join(digest+'  '+name+'\n' for name,digest in sorted(critical.items()))
    with zipfile.ZipFile(target,'x',zipfile.ZIP_DEFLATED,compresslevel=1) as assets:
        assets.writestr(BOX,box)
        assets.writestr('assets/guest-modes.txt',modes)
        assets.writestr('assets/fixtures.sha256',manifest.encode('ascii'))
        assets.writestr('assets/payload.zip',new.getvalue(),compress_type=zipfile.ZIP_STORED)
    print('KEYS_PAYLOAD_OK',sha(new.getvalue()),'worker',sha(worker),'Dexed',CRITICAL[DEX])

def append(shell,assets,target):
    # The launcher is always rebuilt locally; signatures, manifests, scripts
    # and other components of the previous application are not copied.
    with zipfile.ZipFile(target,'x',zipfile.ZIP_DEFLATED,compresslevel=1) as out:
        for src in (shell,assets):
            with zipfile.ZipFile(src) as orig:
                for info in orig.infolist():
                    check(info.filename not in out.namelist(),'duplicate APK entry')
                    out.writestr(info,orig.read(info),compresslevel=1)
        out.write(Path(__file__).with_name('launch.sh'),'assets/command.txt')
    print('KEYS_UNSIGNED_OK',target.stat().st_size)

if __name__=='__main__':
    functions={'assemble':assemble,'append':append}
    functions[sys.argv[1]](*map(Path,sys.argv[2:]))
