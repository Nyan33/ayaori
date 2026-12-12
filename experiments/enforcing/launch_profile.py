# SPDX-License-Identifier: GPL-3.0-only
"""Choose one fixed lab mode at pack time. No Intent extras or external path."""
from pathlib import Path
import os
import sys
import zipfile

KEYS = ("DEXED","DEXED_WINDOW","INTEGRATED","GUI_ONLY","RECOVERY")
MODES = {
    (): "SYNTH_PAIR",
    ("GUI_ONLY",): "SYNTH_WINDOW",
    ("INTEGRATED",): "SYNTH_LIVE",
    ("DEXED",): "DEXED_DSP",
    ("DEXED","RECOVERY"): "DEXED_RECOVERY",
    ("DEXED","DEXED_WINDOW","GUI_ONLY"): "DEXED_WINDOW",
    ("DEXED","DEXED_WINDOW","INTEGRATED"): "DEXED_LIVE",
}
ASSET = "assets/launch-profile.txt"


def select(env):
    for key in KEYS:
        if env.get(key,"false") not in ("true","false"):
            raise ValueError(f"{key} must be true or false")
    enabled = tuple(key for key in KEYS if env.get(key)=="true")
    if enabled not in MODES:
        raise ValueError(f"unsupported test profile: {enabled}")
    return MODES[enabled]


def verify(apk, expected):
    def unique(z, path):
        if z.namelist().count(path)!=1 or z.getinfo(path).file_size<1:
            raise ValueError("missing, empty or duplicate "+path)
        return z.getinfo(path)
    with zipfile.ZipFile(apk) as outer:
        asset = unique(outer, ASSET)
        if asset.file_size > 32 or outer.read(asset)!=expected.encode("ascii"):
            raise ValueError("wrong signed launch profile")
        unique(outer,"lib/arm64-v8a/libayaoribox.so")
        gui = expected not in ("DEXED_DSP","DEXED_RECOVERY")
        if gui:
            unique(outer,"lib/arm64-v8a/libayaorixvfb.so")
            unique(outer,"lib/arm64-v8a/libayaorix11probe.so")
        # Do not unpack or run any nested binary. Cross-check the inventory
        # on both the assembly host and the clean replay host.
        with outer.open(unique(outer,"assets/payload.zip")) as body, zipfile.ZipFile(body) as payload:
            dexed = expected.startswith("DEXED_")
            instrument = "Dexed" if dexed else "note-expression-synth"
            module = f"work/{instrument}.vst3/Contents/x86_64-win/{instrument}.vst3"
            wanted = {module}
            if not dexed or gui:
                wanted.add("work/editor.exe")
            if not dexed or not gui:
                wanted.add("work/stream.exe")
            got = {p for p in payload.namelist() if p.startswith("work/") and
                   p.lower().endswith((".exe",".vst3"))}
            if got!=wanted:
                raise ValueError("wrong workers or instrument for "+expected)
            for path in wanted:
                unique(payload,path)


if __name__=="__main__":
    mode = select(os.environ)
    if len(sys.argv)==2:
        verify(Path(sys.argv[1]),mode)
    elif len(sys.argv)!=1:
        raise SystemExit("usage: launch_profile.py [signed.apk]")
    print(mode)
