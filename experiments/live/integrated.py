# SPDX-License-Identifier: GPL-3.0-only
"""Demand identical G4/-7st input twice. Only real VST UI edits may alter it."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import threading
import time

from measure import classify, RATE, WINDOW

FRAMES = 4096


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def drive(p, fixed, initial=8, on_armed=None, exit_timeout=30):
    check(p.stdout.read(8) == b'AYAEDIT1', 'duplex worker handshake')
    start = time.monotonic()
    notes = [[], []]
    first_change = None
    second = 28 if fixed else None
    for seq in range(512):
        if seq == 14 and on_armed is not None:
            on_armed()
        if second is not None and seq == second+20:
            break
        cmd = ('N' if seq in (initial, second) else
               '-' if seq == initial+12 or (second is not None and seq == second+12) else '.')
        time.sleep(max(0., start+seq*FRAMES/RATE-time.monotonic()))
        p.stdin.write(cmd.encode('ascii'))
        p.stdin.flush()
        index, echoed, bypass = struct.unpack('<HBB', p.stdout.read(4))
        check((index, echoed) == (seq, ord(cmd)), 'response sequence')
        check(bypass in (0, 1), 'invalid bypass')
        if bypass and first_change is None:
            check(not fixed and seq >= 14, 'bypass changed without audio + UI gesture')
            first_change = seq
            second = max(28, seq+8)
        check(bypass == int(first_change is not None), 'bypass regressed')
        block = p.stdout.read(FRAMES*4)
        check(len(block) == FRAMES*4, 'short PCM')
        for offset in range(0, len(block), WINDOW*4):
            pcm = struct.unpack_from('<4096h', block, offset)
            note, peak, _ = classify(pcm)
            check(peak < 32767, 'clipped sample')
            if initial <= seq < initial+12:
                notes[0].append(note)
            elif second is not None and second <= seq < second+12:
                notes[1].append(note)
            elif seq != initial+12 and (second is None or seq != second+12):
                check(peak == 0, 'nonzero PCM outside note and release')
    else:
        raise RuntimeError('no gesture response')
    p.stdin.write(b'q')
    p.stdin.flush()
    check(p.wait(timeout=exit_timeout) == 0, 'worker exit')
    expected = ('C', 'C' if fixed else 'G')
    for labels, pitch in zip(notes, expected):
        check(labels.count(pitch) >= 20 and not labels.count('G' if pitch=='C' else 'C'),
              f'expected {pitch}4, saw {"".join(labels)}')
    return {'request': 'G4 with -7st tuning, twice', 'changed_batch': first_change,
            'second_note_batch': second, 'pcm_windows': [''.join(n) for n in notes],
            'expected': [p+'4' for p in expected], 'batches': seq}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('host', type=Path)
    parser.add_argument('plugin', type=Path)
    parser.add_argument('--mode', choices=['control', 'edit', 'headless'], required=True)
    parser.add_argument('--wine', type=Path)
    args = parser.parse_args()
    flag = {'control': '--live-control', 'edit': '--live', 'headless': '--expression-control'}[args.mode]
    command = [args.host.resolve(), args.plugin.resolve(), flag]
    if args.wine:
        command.insert(0, args.wine)
    log = Path(f'duplex-{args.mode}.log')
    with log.open('wb') as f, subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                               stderr=f) as process:
        stop = threading.Timer(100, process.kill)
        stop.start()
        try:
            report = drive(process, args.mode!='edit')
        finally:
            stop.cancel()
            if process.poll() is None:
                process.kill()
            print(log.read_text(encoding='utf-8', errors='replace')[-3500:])
    trace = log.read_text(encoding='utf-8', errors='replace')
    check(trace.count('LIVE cmd=N ') == 2, 'missing identical input notes')
    if args.mode == 'edit':
        markers = ['VST_VIEW_ATTACHED ', 'DUPLEX_ARMED ', 'beginEdit id=5', 'performEdit id=5 normalized=1',
                   'endEdit id=5', 'EDITOR_OK parameter=', 'DUPLEX_END ', 'REOPEN_OK normalized=1',
                   'VST_VIEW_REMOVED cycle=2']
    elif args.mode == 'control':
        markers = ['VST_VIEW_ATTACHED ', 'DUPLEX_ARMED ', 'DUPLEX_CONTROL_OK unchanged=0']
    else:
        markers = ['STREAM_END ']
    at = -1
    for marker in markers:
        at = trace.find(marker, at+1)
        check(at >= 0, f'missing or out-of-order marker: {marker}')
    print('DUPLEX_VERIFIED', args.mode, json.dumps(report))
    Path(f'duplex-{args.mode}.json').write_text(json.dumps(report, indent=2)+'\n')


if __name__ == '__main__':
    main()
