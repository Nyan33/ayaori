#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the real live child process using an explicitly supplied Dexed 1.1.1."""
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from smoke import require, run

HELLO = struct.pack("<4sIHHI", b"AYK1", 48000, 256, 2, 0)
PACKET = struct.Struct("<4sI512f")


def request(seq, events=(), op=1):
    return struct.pack("<4sIBBH", b"AYK1", seq, op, len(events), 0) + b"".join(
        bytes(item) for item in events).ljust(64, b"\x00")


def perform(command):
    notes = {8: [(60, 106)], 44: [(60, 0)], 180: [(67, 110)],
             216: [(67, 0)], 340: [(60, 104), (67, 106)]}
    # Each pull is a separate exchange; the process must stay alive across notes.
    with subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL) as child:
        try:
            require(child.stdout.read(16) == HELLO, "Wrong handshake")
            samples = []
            for n in range(480):
                child.stdin.write(request(n, notes.get(n, []), 2 if n == 388 else 1))
                child.stdin.flush()
                magic, seq, *pcm = PACKET.unpack(child.stdout.read(PACKET.size))
                require((magic, seq) == (b"AYK1", n), "Unexpected live reply")
                require(all(abs(x) <= 1 for x in pcm), "Invalid floating point audio")
                samples.extend(pcm[::2])
            child.stdin.write(request(480, op=3))
            child.stdin.flush()
            require(child.wait(timeout=5) == 0, "Worker failed to close")
            return samples
        finally:
            if child.poll() is None:
                child.kill()


def level(s, key):
    phase = 440 * 2 ** ((key - 69) / 12) * math.tau / 48000
    return abs(sum(v * complex(math.cos(i * phase), math.sin(i * phase))
                   for i, v in enumerate(s))) * 2 / len(s)


def musical_test(command, mono):
    audio = perform(command)
    for begin, end in [(0, 8), (80, 180), (250, 340), (440, 480)]:
        require(max(map(abs, audio[begin * 256:end * 256])) < 1e-6,
                "Unexpected sound after release")
    for start, key in [(12, 60), (184, 67)]:
        window = audio[start * 256:(start + 16) * 256]
        require(level(window, key) > .05 and level(window, 127 - key) < .01,
                "Missing or incorrect pitch")
    chord = audio[344 * 256:360 * 256]
    c, g = level(chord, 60), level(chord, 67)
    require(c > .05 and (g < .01 if mono else g > .05), "Saved mono state not applied")
    print(f"480 live blocks, C4/off/G4/off/chord/panic, mono={mono}, C4={c:.5f} G4={g:.5f}")


def main():
    worker, project, dexed = map(Path, sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="ayaori-live-") as tmp:
        linked = Path(tmp) / "linked.ayaori"
        mono = Path(tmp) / "mono.ayaori"
        run(worker, "bind", project, 3, dexed, "auto", linked)
        run(worker, "param", linked, 3, dexed, 1823063846, 1, "--confirmed", mono)
        command = [worker, "live", linked, "3", dexed, "--confirmed"]
        musical_test(command, False)
        musical_test([*command[:2], mono, *command[3:]], True)
        last = Path(tmp) / "track16.ayaori"
        run(worker, "bind", project, 16, dexed, "auto", last)
        musical_test([worker, "live", last, "16", dexed, "--confirmed"], False)
        bad = [b"", request(0)[:7], request(4), request(0, op=99), request(0, [(128, 77)]),
               request(0, [(60, 128)]), request(0, [(60, 100)], 3),
               request(0, [(1, 80)]) * 2, request(0, [(60, 111)]) + request(1)[:-1]]
        for data in bad:
            result = subprocess.run(command, input=data, capture_output=True, timeout=5)
            require(result.returncode == 1 and result.stdout.startswith(HELLO)
                    and b"VST3 worker:" in result.stderr, "Malformed input accepted")
        for args in [[*command[:-1], "--unconfirmed"], [*command[:2], project, *command[3:]]]:
            result = subprocess.run(args, input=b"", capture_output=True, timeout=5)
            require(result.returncode == 1 and HELLO not in result.stdout, "Unexpected load")
        clean = subprocess.run(command, input=request(0, [(60, 99)]) + request(1, op=3),
                               capture_output=True, timeout=5)
        require(clean.returncode == 0 and len(clean.stdout) == 16 + PACKET.size,
                "Could not restart and close while held")
        print("Rejected nine broken streams and two unconfirmed bindings; recovery passed")


if __name__ == "__main__":
    main()
