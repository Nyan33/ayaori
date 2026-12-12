# SPDX-License-Identifier: GPL-3.0-only
"""Opt-in second instrument. Never upload the plug-in or the combined APK."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import struct
import subprocess
import threading
import urllib.request
import zipfile

from measure import classify

RELEASE = "https://github.com/asb2m10/dexed/releases/download/v1.1.1/Dexed-1.1.1-win.zip"
ARCHIVE_HASH = "567eabcfd15674aaae51ca8cbe30b003c6562aeb18ee5bef1f86249cbb3e319c"
MODULE = "Dexed.vst3/Contents/x86_64-win/Dexed.vst3"
MODULE_HASH = "1bba6da0ed613c990d2233b62afea93de5c46f197a78c3bbaf01d881a5508378"
IDENTITY = "processor: Dexed class=ABCDEF019182FAEB4447534244657864 version=1.1.1"


def check(ok, reason):
    if not ok:
        raise RuntimeError(reason)


def fetch(dest):
    with urllib.request.urlopen(RELEASE, timeout=90) as response:
        payload = response.read(16*1024*1024)
    check(hashlib.sha256(payload).hexdigest() == ARCHIVE_HASH, "unexpected Dexed archive")
    dest.mkdir(parents=True)
    with zipfile.ZipFile(io.BytesIO(payload)) as archive:
        # Keep the instrument, its manifest and license. Never run the
        # installer, stand-alone executable or bundled CLAP.
        for name in (MODULE, "Dexed.vst3/Contents/Resources/moduleinfo.json", "LICENSE"):
            data = archive.read(name)
            if name == MODULE:
                check(hashlib.sha256(data).hexdigest() == MODULE_HASH, "unexpected Dexed PE")
            (dest/name).parent.mkdir(exist_ok=True, parents=True)
            (dest/name).write_bytes(data)
    print("Dexed 1.1.1", MODULE_HASH)


def render(command, notes):
    # The only data sent to the process are commands. A plug-in writing
    # banners or diagnostics into the binary reply pipe must fail framing.
    inputs = {8: "C", 20: "-", 28: "G", 40: "-"} if notes else {}
    output = bytearray()
    labels = []
    peak = 0
    with subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE) as worker:
        stop = threading.Timer(90, worker.kill)
        stop.start()
        try:
            commands = "".join(inputs.get(i, ".") for i in range(48)) + "q"
            data, err = worker.communicate(commands.encode("ascii"))
        finally:
            stop.cancel()
    trace = err.decode("utf-8", errors="replace")
    print(trace[-1600:])
    check(worker.returncode == 0 and IDENTITY in trace, "Dexed processor not loaded")
    count = 4 if notes else 0
    check(f"STREAM_END batches=48 process=768 events={count}" in trace, "process count")
    packet = 2+4096*4
    check(data[:8] == b"AYALIVE1" and len(data) == 8+48*packet, "PCM pipe header or size")
    for seq in range(48):
        start = 8+seq*packet
        check(data[start:start+2] == bytes([seq, ord(commands[seq])]), "out-of-order packet")
        pcm = data[start+2:start+packet]
        output.extend(pcm)
        for offset in (0, 8192):
            label, level, _ = classify(struct.unpack_from("<4096h", pcm, offset))
            peak = max(peak, level)
            labels.append(label)
            if not notes or seq < 8 or 21 <= seq < 28 or seq > 40:
                check(level == 0, "unexpected audio outside the note and release")
    if notes:
        # The default FM patch has a moving spectrum. Require the initial
        # stable fundamentals, not a pure sine wave throughout the note.
        for target, start in (("C",16), ("G",56)):
            attack = labels[start:start+24]
            check(attack.count(target) >= 6 and not attack.count("G" if target=="C" else "C"),
                  f"unexpected {target} attack: {''.join(attack)}")
        check(100 < peak < 32767, "silence or clipping")
    # Independent reference for the Activity's fixed +12.04 dB output
    # trim. Source PCM is still compared before changing the level.
    check(peak*4<32767, "cannot trim this patch without clipping")
    trimmed = bytearray(len(output))
    for pos,(sample,) in enumerate(struct.iter_unpack("<h",output)):
        struct.pack_into("<h",trimmed,2*pos,sample*4)
    return {"peak": peak, "windows": "".join(labels), "sha256": hashlib.sha256(output).hexdigest(),
            "trimmed_sha256": hashlib.sha256(trimmed).hexdigest()}


def run(args):
    command = [args.host.resolve(), args.plugin.resolve(), "--dexed"]
    if args.wine:
        command.insert(0, args.wine.resolve())
    report = {"fixture": IDENTITY, "silence": render(command, False), "notes": render(command, True)}
    if args.out:
        args.out.write_text(json.dumps(report, indent=2)+"\n")
    print("DEXED_DSP_OK", json.dumps(report))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subs = parser.add_subparsers(dest="action", required=True)
    download = subs.add_parser("fetch")
    download.add_argument("dest", type=Path)
    test = subs.add_parser("run")
    test.add_argument("host", type=Path)
    test.add_argument("plugin", type=Path)
    test.add_argument("--wine", type=Path)
    test.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.action == "fetch":
        fetch(args.dest)
    else:
        run(args)


if __name__ == "__main__":
    main()
