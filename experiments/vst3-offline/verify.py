# SPDX-License-Identifier: GPL-3.0-only
"""Run the CLI in fresh processes and validate its audio without audio hardware."""
from pathlib import Path
import array
import hashlib
import json
import math
import os
import subprocess
import sys
import wave

host = Path("host.exe" if os.name == "nt" else "host").resolve()
plugin = "note-expression-synth.vst3"
score = "notes.csv"
notes = [tuple(map(int, row.split(","))) for row in Path(score).read_text().splitlines()
         if row and not row.startswith("#")]

def require(ok, msg):
    if not ok:
        raise RuntimeError(msg)

def invoke(path, *opts, missing=False):
    require(not Path(path).exists(), "use a fresh directory or move " + path)
    cmd = [host, "missing.vst3" if missing else plugin, score, path, *opts]
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    print(proc.stdout, proc.stderr, flush=True)
    if missing:
        require(proc.returncode == 1 and not Path(path).exists() and
                "module load" in proc.stderr, "missing plug-in did not fail cleanly")
        return
    require(proc.returncode == 0, f"host failed: {proc.returncode}")
    require("VST3 factory: Steinberg" in proc.stdout and
            "processor: Note Expression Synth class=" in proc.stdout and
            "process calls=657" in proc.stdout, "no reference processor trace")
    events = 0 if opts else 2 * len(notes)
    require(f"events={events} " in proc.stdout, "event count")
    if events:
        for start, end, pitch, velocity in notes:
            for label, pos in (("on",start), ("off",end)):
                require(pos % 256 and f"{label} {pitch} frame={pos} offset={pos%256}" in proc.stdout,
                        "missing nonzero sample offset")
    return proc.stdout

def read(path):
    with wave.open(str(path)) as wav:
        require((wav.getnchannels(), wav.getsampwidth(), wav.getframerate(), wav.getnframes(),
                 wav.getcomptype()) == (2, 2, 48000, 168000, "NONE"), "bad PCM header")
        samples = array.array("h",wav.readframes(168000))
    if sys.byteorder != "little":
        samples.byteswap()
    require(len(samples) == 336000, "truncated PCM")
    return samples

def analyze(path):
    pcm = read(path)
    require(max(map(abs, pcm)) < 32767, "clipped PCM")
    ranges = []
    previous = 0
    for start, end, pitch, _ in notes:
        require(not any(pcm[previous*2:start*2]), "leak into pre-roll or rest")
        for ch in range(2):
            channel = pcm[ch::2]
            hits = [i for i in range(start, end+2048) if channel[i]]
            require(hits and start <= hits[0] <= start+16 and end <= hits[-1] < end+1024,
                    f"note {pitch}: onset or release outside envelope")
            sustain = channel[start+512:end-512]
            rms = math.sqrt(sum(x*x for x in sustain)/len(sustain))
            require(rms > 50, "missing sustain")
            ranges.append(dict(key=pitch,channel=ch,onset=hits[0],last=hits[-1],
                               sustain_rms=round(rms,3)))
        previous = end + 1024
    require(not any(pcm[previous*2:]), "stuck note")
    return ranges

if len(sys.argv) == 2:
    # Offline comparison mode: the guest needs neither Python nor the SDK.
    candidate = Path(sys.argv[1])
    print(analyze(candidate))
    control = read("control.wav")
    test = read(candidate)
    print("identical PCM:", control == test,
          "maximum absolute sample difference:", max(abs(a-b) for a,b in zip(control,test)))
    sys.exit(0)

invoke("missing.wav", missing=True)
trace = invoke("control.wav")
invoke("repeat.wav")
invoke("silent.wav","--silent")
require(not any(read("silent.wav")), "counterfactual contains audio")
require(Path("control.wav").read_bytes() == Path("repeat.wav").read_bytes(),
        "fresh processes did not repeat exactly")
result = dict(factory_trace=trace.splitlines(), envelopes=analyze("control.wav"),
              silence=True, repeat_identical=True,
              sha256=hashlib.sha256(Path("control.wav").read_bytes()).hexdigest())
print(json.dumps(result, indent=2))
Path("report.json").write_text(json.dumps(result, indent=2)+"\n")
