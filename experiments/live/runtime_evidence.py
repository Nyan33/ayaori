# SPDX-License-Identifier: GPL-3.0-only
"""Cross-check a downloaded, disposable AVD run, without executing any of its files.

Checks provenance and consistency only, not the sound or window. A build log,
a shell exit code, and an Android app trace are not interchangeable. This is
not cryptographic attestation against somebody rewriting the entire archive.
"""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import re

from dexed import MODULE, MODULE_HASH
from gui_status import read


def require(ok, message):
    if not ok:
        raise ValueError(message)


def one(text, pattern):
    hits = list(re.finditer(pattern,text,re.M))
    require(len(hits)==1, f"expected one {pattern}, got {len(hits)}")
    return hits[0]


def manifest(text):
    rows = {}
    for line in text.splitlines():
        pair = re.fullmatch(r"([0-9a-f]{64})  ([a-zA-Z0-9/_.-]+)",line)
        require(pair and pair[2] not in rows,"invalid or duplicate digest entry")
        rows[pair[2]]=pair[1]
    return rows


def trace(launch, tag, app_pid):
    # Reassemble the exact chunks, including the CRLFs produced by Windows.
    data = bytearray()
    total = None
    pattern = (r"^.*?\s(\d+)\s+\d+\s+I\s+AyaoriProof: "+tag+
               r" (\d+)/(\d+) (\S+)$")
    for item in re.finditer(pattern,launch,re.M):
        pid, offset, length, encoded=item.groups()
        if total is None:
            total=int(length)
        require(int(pid)==app_pid and int(length)==total and int(offset)==len(data)
                and 0<total<=262144 and len(encoded)<=2732, "foreign or out-of-order "+tag+" trace")
        part=base64.b64decode(encoded,validate=True)
        require(len(part)==min(total-len(data),2048) and part,"unexpected chunk length")
        data.extend(part)
    require(total and len(data)==total, "missing or truncated "+tag+" trace")
    return bytes(data)


def audit(folder, graphical, *, recovery=False, launcher=False):
    launch,device,package=(read(folder,name+".log") for name in ("launch","device","package"))
    one(device,r"^uid=2000\(shell\) ")
    one(device,r"^arm64-v8a$")
    one(device,r"^Enforcing$")
    uid=one(package,r"^\s*userId=(1\d{4})\s*$")[1]
    one(package,r"\btargetSdk=35\b")
    origin=one(launch,rf"^.*?\s(\d+)\s+\d+\s+I\s+AyaoriProof: package=dev\.ayaoriqa target=35 UID={uid} PID=(\d+)$")
    require(origin[1]==origin[2], "app PID mismatch")
    app_pid=int(origin[1])
    profile=read(folder,"profile.txt").strip()
    runtime=manifest(read(folder,"runtime.sha256"))
    workers=manifest(read(folder,"workers.sha256"))
    worker="editor.exe" if graphical else "stream.exe"
    plugin=MODULE if MODULE in workers else "note-expression-synth.vst3/Contents/x86_64-win/note-expression-synth.vst3"
    require(worker in workers and plugin in workers,"missing worker or module digest")
    if launcher:
        if plugin==MODULE:
            allowed=("DEXED_WINDOW","DEXED_LIVE") if graphical else (("DEXED_RECOVERY",) if recovery else ("DEXED_DSP",))
        else:
            allowed=("SYNTH_PAIR","SYNTH_WINDOW","SYNTH_LIVE") if graphical else ("SYNTH_PAIR",)
        require(profile in allowed, "unexpected profile for this worker")
        one(launch,rf"^.*?\s{app_pid}\s+\d+\s+I\s+AyaoriProof: LAUNCH_PROFILE {profile}$")
        one(read(folder,"start.log"),r"^Status: ok$")
    if plugin==MODULE:
        require(workers[plugin]==runtime.get("instrument/"+MODULE)==MODULE_HASH,"unexpected Dexed binary")
    paths=["opt/wine/bin/wine","opt/wine/bin/wineserver","opt/wine/lib/wine/x86_64-windows/ntdll.dll"]
    expected={f:runtime.get("guest/"+f) for f in paths}
    box=runtime.get("guest/usr/bin/box64")
    require(box and all(expected.values()),"missing Bionic runtime digest")
    main=("GUI","editor") if graphical else ("TRACE","app")
    runs=[("MISSING","missing"),("IDLE","idle"),main] if recovery else [main]
    roles=["app","launcher","box"] + (["server","desktop"] if graphical else [])
    process_runs={}
    hashes={}
    for tag,name in runs:
        raw=trace(launch,tag,app_pid)
        require(raw==(folder/(name+".log")).read_bytes(), "decoded "+name+" log differs from APK trace")
        hashes[name]=hashlib.sha256(raw).hexdigest()
        log=raw.decode("utf-8",errors="replace").replace("\r\n","\n")
        one(log,r"^SELinux context: u:r:untrusted_app:s0:[^\n]+$")
        path=one(log,r"^install path=(/data/app/[^\n]+/lib/arm64/libayaoribox\.so)$")[1]
        for fn,digest in {**workers,**expected,path:box}.items():
            one(log,"^"+re.escape(digest+"  "+fn)+"$")
        pids={}
        for role in roles:
            group=one(log,rf"^{role} PID=(\d+)\nUid:[ \t]*([0-9 \t]+)\n"
                          r"Gid:[ \t]*([0-9 \t]+)\nCapEff:[ \t]*([a-fA-F0-9]+)$")
            require(group[2].split()==group[3].split()==[uid]*4 and int(group[4],16)==0,
                    "different credentials: "+role)
            pids[role]=int(group[1])
        require(pids["app"]==app_pid and len(set(pids.values()))==len(roles),"unexpected process identity")
        process_runs[name]=pids
    require(len({ids["box"] for ids in process_runs.values()})==len(runs),"missing distinct worker")
    return {"uid":int(uid), "processes":process_runs, "launcher_checked":launcher,
            "trace_sha256":hashes,"worker_sha256":workers[worker],"module_sha256":workers[plugin]}


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder",type=Path)
    selector=parser.add_mutually_exclusive_group()
    selector.add_argument("--window",action="store_true")
    selector.add_argument("--recovery",action="store_true")
    parser.add_argument("--launcher",action="store_true")
    args=parser.parse_args()
    print("AVD_RUNTIME_MATCH",json.dumps(audit(args.folder,args.window,recovery=args.recovery,
                                               launcher=args.launcher)))
