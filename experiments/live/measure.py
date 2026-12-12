# SPDX-License-Identifier: GPL-3.0-only
"""Test the PCM from the host monitor, never a WAV written by the fixture."""
from array import array
import json
from math import cos, pi, sqrt
from pathlib import Path
import sys
import os
import struct
import wave

RATE, WINDOW, CHANNELS = 48000, 2048, 2
CHUNK = WINDOW * CHANNELS * 2
ZERO_WINDOW = bytes(CHUNK)
# Allow moderate signal fragmentation under TCG. These aren't latency claims.
MIN_TONE_WINDOWS, MIN_QUIET = 6, 3  # >250 ms recognized per note; 128 ms quiet window
MERGE_WINDOWS = 24  # group tone fragments separated by up to approx. one second
TARGET = (261.625565, 391.995436)
QUIET_PEAK = 24  # <= -62 dBFS peak across both channels


def spectral_power(samples, hz):
    c = 2 * cos(2 * pi * hz / RATE)
    a = b = 0.0
    for v in samples:
        a, b = v + c * a - b, a
    return max(0.0, a*a + b*b - c*a*b)


def classify(samples, chord=False):
    low, high = min(samples), max(samples)
    peak = max(-low, high)
    if peak <= QUIET_PEAK:
        return '-', peak, 0.0
    # Use the stronger channel, not a stereo sum that can cancel.
    left, right = samples[::2], samples[1::2]
    left_energy = sum(v*v for v in left)
    right_energy = sum(v*v for v in right)
    xs, energy = (left, left_energy) if left_energy >= right_energy else (right, right_energy)
    if energy < WINDOW * 45**2:
        return '?', peak, 0.0
    power = [spectral_power(xs, f) for f in TARGET]
    if chord:
        # Dexed 1.1.1 default patch: C4+G4 before Mono Mode. Neither
        # a louder C4 nor a single G4 can satisfy the two-voice gate.
        # Keep the original absolute energy, pitch and silence limits.
        balanced = min(power) >= .5*max(power)
        coherence = 2*min(power)/(energy*WINDOW)
        if balanced and coherence >= .25 and all(
                abs(max(range(-7,8), key=lambda k: spectral_power(xs, hz+4*k))) <= 2
                for hz in TARGET):
            return 'P', peak, round(coherence,4)
    note = max(range(2), key=power.__getitem__)
    # Verify an absolute-coherent signal and separate both candidates. Weak
    # unrelated sounds or dropouts must not count as recognized notes.
    coherence = (2 * power[note]) / (energy * WINDOW)
    if coherence >= 0.18 and power[note] >= 5 * max(power[1-note], 1):
        dominant = max(range(-7, 8), key=lambda k: spectral_power(xs, TARGET[note] + 4*k))
        if abs(dominant) <= 2:
            return 'CG'[note], peak, round(coherence, 4)
    return '?', peak, round(coherence, 4)


def groups(labels, value):
    hits = [i for i, lbl in enumerate(labels) if lbl == value]
    out = []
    for h in hits:
        if not out or h - out[-1][-1] > MERGE_WINDOWS:
            out.append([])
        out[-1].append(h)
    return [group for group in out if len(group) >= MIN_TONE_WINDOWS]


def max_quiet(labels):
    return max(map(len, ''.join(labels).replace('P', ' ').replace('C', ' ').replace('G', ' ').replace('?', ' ').split()), default=0)


def audible_span(labels, first, last):
    # The pitch detector sees the attack, not the end of an FM note.
    # Retain the real decay and the nearest measured quiet run. Neither
    # trailing samples nor silence may be synthesized in the evidence.
    def pad(neighbors):
        quiet = edge = 0
        for distance, label in enumerate(neighbors, 1):
            if label == "-":
                quiet += 1
                if quiet >= MIN_QUIET:
                    edge = distance
                if quiet >= 12:
                    break
            elif edge:
                break
            else:
                quiet = 0
        # The failure artifact may not have a quiet span at all.
        return edge or min(len(neighbors), 12)

    left = pad(labels[max(0, first-120):first][::-1])
    right = pad(labels[last+1:last+121])
    return first-left, last+1+right


def cut(path, raw, start, end):
    with raw.open('rb') as f, wave.open(str(path), 'wb') as w:
        f.seek(max(44,int(os.environ.get('AYAORI_START','0')))+start*CHUNK)
        w.setparams((CHANNELS, 2, RATE, 0, 'NONE', 'not compressed'))
        for _ in range(end-start):
            w.writeframesraw(f.read(CHUNK))


def measure(raw, output, chord=False):
    first,second = ('P','C') if chord else ('C','G')
    names = ('C4+G4','C4') if chord else ('C4','G4')
    frequencies = (TARGET,TARGET[0]) if chord else TARGET
    labels, peaks, coherence = [], [], []
    with raw.open('rb') as f:
        # QEMU finalizes RIFF sizes on shutdown. Inspect the live file under
        # a fixed upper bound, parse format from the device, and disregard
        # only its two unfinished size fields.
        header=f.read(44)
        if (len(header)!=44 or header[:4]!=b'RIFF' or header[8:16]!=b'WAVEfmt ' or
            header[36:40]!=b'data' or struct.unpack_from('<IHHIIHH',header,16)!=
            (16,1,2,48000,192000,4,16)):
            raise ValueError('expected QEMU output driver at 48k stereo PCM16')
        end=raw.stat().st_size
        start=max(44,int(os.environ.get('AYAORI_START','0')))
        if start>=end:
            raise ValueError('emulator output did not advance')
        f.seek(start)
        while f.tell()+CHUNK<=end and len(data := f.read(CHUNK)) == CHUNK:
            # Device idle windows are typically exact zero.
            if data == ZERO_WINDOW:
                labels.append('-')
                peaks.append(0)
                coherence.append(0.0)
                continue
            pcm = array('h')
            pcm.frombytes(data)
            if sys.byteorder != 'little':
                pcm.byteswap()
            lbl, pk, coh = classify(pcm, chord)
            labels.append(lbl)
            peaks.append(pk)
            coherence.append(coh)
    report = {
        'input': 'host-side QEMU virtual sound card output (not a guest WAV)',
        'channels': CHANNELS, 'sample_rate_hz': RATE, 'window_frames': WINDOW,
        'capture_duration_s': round(len(labels)*WINDOW/RATE, 3),
        'peak_s16': max(peaks, default=0), 'window_counts': {x: labels.count(x) for x in ('-?CGP' if chord else '-?CG')},
        'verified': False,
    }
    cg, gg = groups(labels, first), groups(labels, second)
    sep = [0, 0, 0]
    phrase = None
    if len(cg)==len(gg)==1 and (not chord or not groups(labels,'G')):
        c, g = cg[0], gg[0]
        if c[-1] < g[0]:
            a,b,c0,d = c[0],c[-1],g[0],g[-1]
            sep = [max_quiet(labels[max(0,a-120):a]),
                   max_quiet(labels[b+1:c0]), max_quiet(labels[d+1:d+120])]
            phrase = c, g
    report['longest_quiet_spans_ms'] = [round(n*WINDOW*1000/RATE) for n in sep]
    if phrase:
        report['notes'] = [
            {'note': note, 'target_hz': f, 'start_s': round(hits[0]*WINDOW/RATE, 3),
             'end_s': round((hits[-1]+1)*WINDOW/RATE, 3),
             'recognized_windows': len(hits), 'span_windows': hits[-1]-hits[0]+1,
             'recognized_ms': round(len(hits)*WINDOW*1000/RATE),
             'quiet_windows_during_tone': labels[hits[0]:hits[-1]+1].count('-'),
             'median_coherence': sorted(coherence[i] for i in hits)[len(hits)//2]}
            for note, f, hits in zip(names, frequencies, phrase)]
        report['verified'] = min(sep) >= MIN_QUIET and max(
            peaks[phrase[0][0]:phrase[1][-1]+1], default=0
        ) < 32767
        # The raw trace stays off artifacts. Crop only measured monitor PCM;
        # if a slow VM leaves a very long gap, preserve each note separately.
        bounds = audible_span(labels, phrase[0][0], phrase[1][-1])
        if bounds[1]-bounds[0] <= (RATE//WINDOW)*60:
            cut(output/'android-output.wav', raw, *bounds)
            report["saved_window_range"] = list(bounds)
        else:
            for n, hits in zip(names,phrase):
                left, right = audible_span(labels, hits[0], hits[-1])
                end = min(right, left+(RATE//WINDOW)*30)
                cut(output/f'android-output-{n}.wav', raw, left, end)
    elif os.environ.get("DEXED")=="true" and labels and len(labels)*WINDOW<=RATE*30:
        # Keep a bounded, failed live capture for diagnosis, explicitly
        # separate from a validated output clip. Never upload idle minutes.
        cut(output/"unverified-device.wav",raw,0,len(labels))
    evidence = json.dumps(report,indent=2) + '\n'
    (output/'android-audio.json').write_text(evidence)
    print(evidence,end='')
    if not report['verified']:
        raise SystemExit(f'Missing ordered {names}, clean gaps or sufficient audible output')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit('measure.py monitor.pcm evidence-dir')
    paired = os.environ.get("DEXED_WINDOW")=="true" and os.environ.get("INTEGRATED")=="true"
    measure(Path(sys.argv[1]), Path(sys.argv[2]), paired)
