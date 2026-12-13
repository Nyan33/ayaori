#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""An opt-in acceptance test using an explicitly supplied Linux Dexed release."""
import argparse
from array import array
import json
import math
from pathlib import Path
import shutil
import subprocess
import tempfile
import wave

def require(test, message):
    if not test:
        raise RuntimeError(message)

def run(worker, *args, fail=False):
    p = subprocess.run([worker, *map(str, args)], capture_output=True, timeout=20)
    if fail:
        require(p.returncode != 0, "Invalid binding unexpectedly loaded")
    else:
        require(p.returncode == 0, p.stderr.decode(errors="replace"))

def load(path):
    with wave.open(str(path)) as w:
        require((w.getframerate(), w.getnchannels(), w.getsampwidth()) == (48000, 2, 2), "wrong WAV format")
        pcm = array("h", w.readframes(w.getnframes()))
    return pcm

def main():
    p = argparse.ArgumentParser()
    p.add_argument("worker")
    p.add_argument("project", type=Path)
    p.add_argument("dexed", type=Path)
    a = p.parse_args()
    with tempfile.TemporaryDirectory(prefix="ayaori-vst3-") as tmp:
        base = Path(tmp)
        song, first, second = [base / f for f in ("linked.ayaori", "first.wav", "reopened.wav")]
        run(a.worker, "bind", a.project, 3, a.dexed, "auto", song)
        encoded = json.loads(song.read_text())
        require(encoded["schema"] == 9 and len(encoded["vst3"]) == 1, "wrong project schema")
        require(str(a.dexed) not in song.read_text(), "machine-specific path leaked into project")
        require(encoded["tracks"] == json.loads(a.project.read_text())["tracks"], "MIDI changed during binding")
        require(bytes.fromhex(encoded["vst3"][0][3]), "missing saved state")
        run(a.worker, "render", song, 3, a.dexed, first)
        run(a.worker, "render", song, 3, a.dexed, second)
        x,y = load(first),load(second)
        require(len(x)==len(y)==1536000 and max(map(abs,x))>100, "silent or truncated audio")
        difference = [int(i)-int(j) for i,j in zip(x,y)]
        signal = sum(i*i for i in x)
        error = sum(i*i for i in difference)
        require(error/signal < 1e-10, "reopen changed the preset or MIDI output")
        text = f"{10*math.log10(error/signal):.1f} dB" if error else "bit-identical"
        copied = base / "Dexed.vst3"
        shutil.copytree(a.dexed,copied)
        with (copied/"Contents/x86_64-linux/Dexed.so").open("ab") as f:
            f.write(b"fingerprint mismatch negative control")
        rejected = base/"rejected.wav"
        run(a.worker, "render", song, 3, copied, rejected, fail=True)
        require(not rejected.exists(), "failed render created an output")
        relinked=base/"relinked.ayaori"
        run(a.worker,"relink",song,3,copied,relinked)
        moved=json.loads(relinked.read_text())["vst3"][0]
        original=encoded["vst3"][0]
        require(moved[:2]==original[:2] and moved[2]!=original[2] and moved[3]==original[3],
                "Explicit relink did not preserve the class and processor state")
        restored=base/"relinked.wav"
        run(a.worker,"render",relinked,3,copied,restored)
        z=load(restored)
        require(len(z)==len(x) and sum((i-j)**2 for i,j in zip(x,z))/signal<1e-10,
                "Relink changed the audio")
        print(f"VST3 round trip: {len(x)} samples, {text}; unexpected binary refused, explicit relink retained state")
if __name__ == "__main__":
    main()
