#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Stage Android Xvfb/probe with native dependencies in APK lib paths."""
from collections import deque
from pathlib import Path
import hashlib
import os
import re
import shutil
import subprocess
import zipfile

root = Path(__file__).resolve().parent
a = root/'root-aarch64/data/data/com.termux/files/usr'
x = root/'root-x86_64/data/data/com.termux/files/usr'
stage = root/'apk-stage'
if stage.exists() and any(stage.iterdir()):
    raise SystemExit('Use a clean stage; never mix GDI and Vulkan dependencies')
NAMES = {'Xvfb': 'libayaorixvfb.so', 'xkbcomp': 'libayaorixkbcomp.so'}
aliases = {}
NATIVE_SYSTEM = {'libc.so','libm.so','libdl.so','liblog.so','libandroid.so'}
def dynamic(path):
    out = subprocess.check_output(['readelf','-d',str(path)],text=True)
    return re.findall(r'NEEDED.*?\[([^]]+)\]',out)
def stage_deps(out, queue, base, xcb, native=False):
    out.mkdir(parents=True,exist_ok=True)
    copied = set()
    while queue:
        path, name = queue.popleft()
        if name in copied:
            continue
        if not path.is_file():
            raise SystemExit(f'Missing dependency: {path}')
        installed = name
        if native and not re.fullmatch(r'lib[\w.+-]+\.so',name):
            if not re.fullmatch(r'lib[\w.+-]+\.so(?:\.\d+)+',name):
                raise SystemExit(f'Unexpected SONAME {name}')
            # Android APK libs must end in .so. Installed contents are
            # untouched and read-only; a private filename alias points
            # into nativeLibraryDir for the original versioned SONAME.
            installed = 'libayaoriver_'+name.replace('.','_')+'.so'
            aliases[name] = installed
        shutil.copyfile(path,out/installed)
        copied.add(name)
        for dep in dynamic(path):
            if dep in NATIVE_SYSTEM:
                continue
            queue.append((xcb if dep == 'libxcb.so' else base/'lib'/dep,dep))
    return sorted(copied)
paths=[(root/'build-xvfb/hw/vfb/Xvfb',NAMES['Xvfb']),
       (root/'libayaorix11probe.so','libayaorix11probe.so')]
paths += [(a/'bin'/n,NAMES[n]) for n in ('xkbcomp',)]
# Box64's stock fontconfig wrapper asks Android for this native library.
# Include its signed ARM64 dependency closure rather than relying solely on
# emulated x86-64 fontconfig's unavailable glibc-compatible symbol.
# Keep the GDI control's native dependencies identical to the minimal
# Xvfb profile that reached a real Explorer desktop in run 49008029728.
# The expanded graphics profile is a separate, explicit experiment.
paths += [(a/'lib/libfontconfig.so','libfontconfig.so')]
if os.environ.get('AYAORI_VULKAN') == '1':
    paths += [(a/'lib'/name,name) for name in (
        'libX11-xcb.so','libXcursor.so','libXfixes.so','libXi.so',
        'libXinerama.so','libXrandr.so','libXrender.so')]
    paths += [(a/'lib/libvulkan.so','libvulkan.so'),
              (a/'lib/libvulkan_lvp.so','libvulkan_lvp.so'),
              (root/'libayaorivkprobe.so','libayaorivkprobe.so')]
    aliases['libvulkan.so.1']='libvulkan.so'

host = stage/'lib/arm64-v8a'
n = stage_deps(host,deque(paths),a,root/'build-xcb-aarch64/src/.libs/libxcb.so',native=True)
print('native ARM64:',n)
# X86 Bionic libraries may also be used as Box64 guest inputs. Keep them
# outside of APK native paths: they are not executable objects for Android.
guest = ['libX11.so','libXext.so','libXfixes.so','libXrender.so','libXrandr.so',
         'libfreetype.so','libfontconfig.so','libXcursor.so','libXi.so','libXinerama.so','libxshmfence.so']
g = stage_deps(stage/'guest',deque((x/'lib'/p,p) for p in guest),x,
               root/'build-xcb-x86_64/src/.libs/libxcb.so')
print('guest X86_64:',g)
assets = stage/'assets'
assets.mkdir(parents=True,exist_ok=True)
(assets/'aliases.tsv').write_text(''.join(f'{a} {b}\n' for a,b in sorted(aliases.items())))
with zipfile.ZipFile(assets/'x11-data.zip','w',zipfile.ZIP_DEFLATED) as z:
    for f in sorted((a/'share/xkeyboard-config-2').rglob('*')):
        if f.is_file() and not f.is_symlink():
            z.write(f,f"share/X11/xkb/{f.relative_to(a/'share/xkeyboard-config-2').as_posix()}")
    font = a/'share/fonts/misc'
    fixed = '-misc-fixed-medium-r-semicondensed--13-120-75-75-c-60-iso8859-1'
    for name in ('6x13-ISO8859-1.pcf.gz','cursor.pcf.gz'):
        z.write(font/name,'share/fonts/misc/'+name)
    z.writestr('share/fonts/misc/fonts.dir',f"2\n6x13-ISO8859-1.pcf.gz {fixed}\ncursor.pcf.gz cursor\n")
    z.writestr('share/fonts/misc/fonts.alias',f"fixed {fixed}\n")
    for ff in sorted((a/'share/fonts/TTF').glob('DejaVuSans*.ttf')):
        z.write(ff,'share/fonts/TTF/'+ff.name)
    z.writestr('etc/ayaori-fonts.conf',"""<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">
<fontconfig>
 <dir>/system/fonts</dir>
 <dir>/data/data/dev.ayaoriqa/files/rootfs/usr/share/fonts/TTF</dir>
 <cachedir>/data/data/dev.ayaoriqa/files/rootfs/usr/tmp/fontconfig</cachedir>
</fontconfig>
""")
for p in sorted(stage.rglob('*')):
    if p.is_file():
        print(hashlib.sha256(p.read_bytes()).hexdigest(),p.relative_to(stage))
