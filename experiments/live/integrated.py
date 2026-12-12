# SPDX-License-Identifier: GPL-3.0-only
"""Demand identical input twice for one component. Only real VST UI edits may alter it."""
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


def recall_attack(p,dexed):
    # Re-use the exact input from the live case after replacing the complete
    # instance. No output target or parameter is sent on this pipe.
    check(p.stdout.read(8)==b'AYARCL01','fresh audio worker handshake')
    labels=[]
    for seq in range(28):
        command='N' if seq==8 else '-' if seq==20 else '.'
        p.stdin.write(command.encode('ascii'))
        p.stdin.flush()
        index,echo,writes=struct.unpack('<HBB',p.stdout.read(4))
        check((index,echo,writes)==(seq,ord(command),0),'unexpected recall command or edit')
        block=p.stdout.read(FRAMES*4)
        check(len(block)==FRAMES*4,'short recall PCM')
        for offset in range(0,len(block),WINDOW*4):
            note,peak,_=classify(struct.unpack_from('<4096h',block,offset),dexed)
            check(peak<32767,'recall clipped')
            if 8<=seq<20:
                labels.append(note)
            elif seq!=20:
                check(peak==0,'nonzero PCM outside recalled note or release')
    p.stdin.write(b'q')
    p.stdin.flush()
    expected='C' if dexed else 'G'
    check(labels.count(expected)>=(6 if dexed else 20) and not set(labels)&(set('PCG')-{expected}),
          f'wrong recalled DSP: {"".join(labels)}')
    return {'note':expected+'4','parameter_writes':0,'pcm_windows':''.join(labels)}


def drive(p, fixed, initial=8, on_armed=None, exit_timeout=30, dexed=False):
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
        index, echoed, applied = struct.unpack('<HBB', p.stdout.read(4))
        check((index, echoed) == (seq, ord(cmd)), 'response sequence')
        check(applied in (0, 1), 'invalid switch')
        if applied and first_change is None:
            check(not fixed and seq >= 14, 'switch changed without audio + UI gesture')
            first_change = seq
            second = max(28, seq+8)
        check(applied == int(first_change is not None), 'switch regressed')
        block = p.stdout.read(FRAMES*4)
        check(len(block) == FRAMES*4, 'short PCM')
        for offset in range(0, len(block), WINDOW*4):
            pcm = struct.unpack_from('<4096h', block, offset)
            note, peak, _ = classify(pcm, dexed)
            check(peak * (3 if dexed else 1) < 32767, 'monitor would clip')
            if initial <= seq < initial+12:
                notes[0].append(note)
            elif second is not None and second <= seq < second+12:
                notes[1].append(note)
            elif seq != initial+12 and (second is None or seq != second+12):
                check(peak == 0, 'nonzero PCM outside note and release')
    else:
        raise RuntimeError('no gesture response')
    p.stdin.write(b'q' if fixed else b'r')
    p.stdin.flush()
    recall=None if fixed else recall_attack(p,dexed)
    check(p.wait(timeout=exit_timeout) == 0, 'worker exit')
    if dexed:
        expected = ('P','P' if fixed else 'C')
        request = 'C4+G4, twice'
    else:
        expected = ('C','C' if fixed else 'G')
        request = 'G4 with -7st tuning, twice'
    names = {'P':'C4+G4', 'C':'C4', 'G':'G4'}
    for labels, pitch in zip(notes, expected):
        # The default FM patch has a moving spectrum. Require its initial
        # attack, not sustained pure tones throughout the note.
        check(labels.count(pitch) >= (6 if dexed else 20) and not (set(labels) & (set(names)-{pitch})),
              f'expected {names[pitch]}, saw {"".join(labels)}')
    return {'request': request, 'changed_batch': first_change,
            'second_note_batch': second, 'pcm_windows': [''.join(n) for n in notes],
            'expected': [names[p] for p in expected], 'batches': seq, 'state_replay': recall}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('host', type=Path)
    parser.add_argument('plugin', type=Path)
    parser.add_argument('--mode', choices=['control', 'edit', 'headless'], required=True)
    parser.add_argument('--wine', type=Path)
    parser.add_argument('--dexed',action='store_true')
    args = parser.parse_args()
    flag = {'control': '--live-control', 'edit': '--live', 'headless': '--expression-control'}[args.mode]
    if args.dexed:
        check(args.mode!='headless', 'Dexed needs its controller')
        flag = '--dexed-control' if args.mode=='control' else '--dexed-live'
    command = [args.host.resolve(), args.plugin.resolve(), flag]
    if args.wine:
        command.insert(0, args.wine)
    log = Path(f'duplex-{args.mode}.log')
    with log.open('wb') as f, subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                               stderr=f) as process:
        stop = threading.Timer(100, process.kill)
        stop.start()
        try:
            report = drive(process, args.mode!='edit', dexed=args.dexed)
        finally:
            stop.cancel()
            if process.poll() is None:
                process.kill()
            print(log.read_text(encoding='utf-8', errors='replace')[-3500:])
    trace = log.read_text(encoding='utf-8', errors='replace')
    if args.dexed:
        import re
        match = re.search(r'^DEXED_CONTROLLER params=[1-9]\d* mono_id=(\d+)$',trace,re.M)
        check(match is not None, 'missing Dexed controller parameter')
        parameter = match[1]
        check(len(re.findall(r'^CHORD cmd=N batch=\d+ pitches=60,67 mono=[01]$',trace,re.M))==2,
              'missing identical C4+G4 attacks')
        check('events=8' in trace, 'missing paired releases')
    else:
        parameter = '5'
        check(trace.count('LIVE cmd=N ') == 2, 'missing identical input notes')
    if args.mode == 'edit':
        markers = ['VST_VIEW_ATTACHED ', 'DUPLEX_ARMED ', f'beginEdit id={parameter}', f'performEdit id={parameter} normalized=1',
                   f'endEdit id={parameter}', 'EDITOR_OK parameter=', 'DUPLEX_END ', 'REOPEN_OK normalized=1',
                   'VST_VIEW_REMOVED cycle=2', 'STATE_CAPTURED processor_bytes=',
                   'VST_SESSION_CLOSED original', 'RECALL_CONFIGURED ',
                   f'STATE_RECALLED id={parameter} before=0 after=1 ', 'RECALL cmd=N batch=8 ',
                   'RECALL cmd=- batch=20 ', 'RECALL_END batches=28 process=448 ',
                   'VST_SESSION_CLOSED restored', 'VST_MODULE_RELEASED', 'VST_HOST_CLOSED']
    elif args.mode == 'control':
        markers = ['VST_VIEW_ATTACHED ', 'DUPLEX_ARMED ', 'DUPLEX_CONTROL_OK unchanged=0',
                   'VST_SESSION_CLOSED original', 'VST_MODULE_RELEASED', 'VST_HOST_CLOSED']
    else:
        markers = ['STREAM_END ']
    at = -1
    for marker in markers:
        at = trace.find(marker, at+1)
        check(at >= 0, f'missing or out-of-order marker: {marker}')
    if args.mode=="edit":
        check(Path("editor-restored.bmp").is_file(), "missing restored editor")
        report["fresh_instance"] = "switch restored from opaque state; no second click"
    print('DUPLEX_VERIFIED', args.mode, json.dumps(report))
    Path(f'duplex-{args.mode}.json').write_text(json.dumps(report, indent=2)+'\n')


if __name__ == '__main__':
    main()
