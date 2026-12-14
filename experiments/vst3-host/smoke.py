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
    p.add_argument("--effect", type=Path, help="Optional explicitly supplied Steinberg adelay example")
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
        # Bind the last available track of an old project. Its two new clip
        # IDs must not reuse old note IDs. Supply the original track 3 notes
        # with fresh IDs, and compare the external output at the new address.
        last = base / "last.ayaori"
        run(a.worker, "bind", a.project, 16, a.dexed, "auto", last)
        expanded = json.loads(last.read_text())
        previous = json.loads(a.project.read_text())
        require(expanded["schema"] == 10 and expanded["vst3"][0][0] == 16 and
                expanded["tracks"][:3] == previous["tracks"] and
                expanded["playlist"]["channels"][15][0] == 1 and
                expanded["nextId"] == previous["nextId"]+2, "wrong expanded binding")
        for target, original in zip(expanded["tracks"][15]["clips"], previous["tracks"][2]["clips"]):
            for _, *note in original["notes"]:
                target["notes"].append([expanded["nextId"], *note])
                expanded["nextId"] += 1
        last.write_text(json.dumps(expanded, separators=(",", ":")))
        late = base / "last.wav"
        run(a.worker, "render", last, 16, a.dexed, late)
        output = load(late)
        require(len(output)==len(x) and sum((i-j)**2 for i,j in zip(x,output))/signal<1e-10,
                "Track 16 did not recall the same notes and preset")
        for index in ("0", "016", "-1", "+1", "3x", "17", "2147483648"):
            run(a.worker, "bind", a.project, index, a.dexed, "auto", base/"bad.ayaori", fail=True)
            require(not (base/"bad.ayaori").exists(), "Invalid track created an output")
        print("Track 16: independent IDs, matching Dexed audio, malformed track IDs refused")
        if a.effect:
            inserted, wet = base/"inserted.ayaori", base/"wet.wav"
            run(a.worker, "bind-fx", last, 15, a.effect, "auto", inserted, fail=True)
            run(a.worker, "bind-fx", last, 16, a.effect, "auto", inserted)
            recalled = json.loads(inserted.read_text())
            require(recalled["vst3fx"][0][0]==16 and recalled["vst3"]==expanded["vst3"],
                    "Effect bound to a different instrument")
            run(a.worker, "effect", inserted, 16, a.effect, late, wet)
            processed = load(wet)
            require(len(processed)==len(output) and max(map(abs,processed))>100 and processed!=output,
                    "No effect output on track 16")
            print("Track 16: adelay changed the signal without replacing the instrument")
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
