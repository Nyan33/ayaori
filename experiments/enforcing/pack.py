# SPDX-License-Identifier: GPL-3.0-only
"""Put native ELF code in the signed APK's arm64-v8a library area only."""
from pathlib import Path
import os,zipfile
from launch_profile import ASSET, select
base=Path("guest")
modes=[]
native=0
# Box64's guest loader requires the Unix owner-execute metadata on its
# x86-64 inputs. Limit that to the three upstream Wine loader/server files.
wine_inputs={"opt/wine/bin/wineserver",
             "opt/wine/lib/wine/x86_64-unix/wine",
             "opt/wine/lib/wine/x86_64-unix/wine-preloader"}
guest_modes=[]
with zipfile.ZipFile("unsigned.apk","a",compression=zipfile.ZIP_DEFLATED,compresslevel=1) as apk:
    with zipfile.ZipFile("payload.zip","w",zipfile.ZIP_DEFLATED,compresslevel=1) as z:
        for f in sorted(base.rglob("*")):
            name=f.relative_to(base).as_posix()
            if f.is_symlink():
                link=os.readlink(f)
                assert not link.startswith("/") and (f.parent/link).resolve().is_relative_to(base.resolve())
                modes.append("l\t"+name+"\t"+link)
            elif f.is_dir() and name.startswith('home/xuser/.wine/'):
                # Preserve the template's empty temp, profile and system folders.
                modes.append("d\t"+name)
            elif f.is_file():
                data=f.read_bytes()
                # AArch64: use PackageManager's read-only nativeLibraryDir. No
                # chmod, extraction of executable host code or policy changes.
                if data.startswith(b"\x7fELF") and int.from_bytes(data[18:20],"little")==183:
                    assert name=="usr/bin/box64"
                    lib="libayaoribox.so"
                    apk.writestr("lib/arm64-v8a/"+lib,data)
                    modes.append("n\t"+name+"\t"+lib)
                    native+=1
                else:
                    # Wine for x86_64 and PE files are input to Box64, not
                    # Android-native libraries; leave bytes and ABI intact.
                    if name in wine_inputs:
                        assert data[:4]==b"\x7fELF" and int.from_bytes(data[18:20],"little")==62
                        assert f.stat().st_mode & 0o100
                        guest_modes.append(name)
                    z.writestr(name,data)
        z.writestr("permissions.tsv","\n".join(modes)+"\n")
    for installed in sorted(Path('stage/lib/arm64-v8a').glob('lib*.so')):
        with installed.open('rb') as exe:
            hdr=exe.read(20)
        if hdr[:4]!=b"\x7fELF" or int.from_bytes(hdr[18:20],"little")!=183:
            raise ValueError('non-ARM native library')
        apk.write(installed,'lib/arm64-v8a/'+installed.name)
    assert set(guest_modes)==wine_inputs
    apk.writestr("assets/guest-modes.txt","\n".join(guest_modes)+"\n")
    apk.write("payload.zip","assets/payload.zip",compress_type=zipfile.ZIP_STORED)
    apk.write("experiments/enforcing/run.sh","assets/command.txt")
    apk.writestr(ASSET,select(os.environ).encode("ascii"))
    assert "lib/arm64-v8a/libayaoribox.so" in apk.namelist()
print(native,"installed Bionic ARM64 executable; no runtime patches")
