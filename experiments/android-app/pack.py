# SPDX-License-Identifier: GPL-3.0-only
from pathlib import Path
import os,zipfile
base=Path("guest")
before=b"/data/data/com.winlator/files/rootfs"
after=b"/data/data/dev.ayaoriqa/files/rootfs"
assert len(before)==len(after)
modes=[]
changed=0
with zipfile.ZipFile("payload.zip","w",zipfile.ZIP_DEFLATED,compresslevel=1) as z:
    for f in sorted(base.rglob("*")):
        name=f.relative_to(base).as_posix()
        if name.startswith("data/"): continue # omit the previous chroot's loopback link
        if f.is_symlink():
            link=os.readlink(f)
            assert not link.startswith("/") and (f.parent/link).resolve().is_relative_to(base.resolve())
            modes.append("l\t"+name+"\t"+link)
        elif f.is_file():
            data=f.read_bytes()
            # Relocate the guest's private Linux loader paths only.
            if before in data:
                assert not name.startswith("work/") and not data.startswith(b"MZ")
                data=data.replace(before,after)
                changed+=1
            if os.access(f,os.X_OK): modes.append("x\t"+name)
            z.writestr(name,data)
    z.writestr("permissions.tsv","\n".join(modes)+"\n")
    z.write("experiments/android-app/run.sh","run.sh")
print("Linux files with relocated private path:",changed)
with zipfile.ZipFile("unsigned.apk","a") as apk:
    apk.write("payload.zip","assets/payload.zip",compress_type=zipfile.ZIP_STORED)
