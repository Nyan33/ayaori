# SPDX-License-Identifier: GPL-3.0-only
"""Compare in-app measurements with pinned Windows controls, not copied WAVs."""
from pathlib import Path
import array
import hashlib
import re
import sys
import wave

def require(ok, message):
    if not ok:
        raise ValueError(message)

trace=Path('evidence/app.log').read_text(errors='replace')
report=Path('evidence/launch.log').read_text(errors='replace')
require(trace.count('VST3 factory: Steinberg Media Technologies')==3, 'factory trace')
require(trace.count('processor: Note Expression Synth class=6EE65CD1B83A4AF480AA7929AEA6B8A0')==3,
        'processor trace')
require(trace.count('IAudioProcessor ready, offline F32 stereo 48000 Hz, 256 frames')==3,
        'audio processor trace')
require(re.findall(r'process calls=657 events=(\d+) samples/channel=168000',trace)==['8','0','8'],
        'unexpected VST3 event sequence')
for line in Path('control/notes.csv').read_text().splitlines():
    if not line or line.startswith('#'):
        continue
    start,end,key,velocity=map(int,line.split(','))
    for tag,frame in [('on',start),('off',end)]:
        expected=f'{tag} {key} frame={frame} offset={frame%256}'
        require(frame%256 and trace.splitlines().count(expected)==2,'offset mismatch: '+expected)
rows=re.findall(r'AyaoriProof: WAV (\w+\.wav) frames=(\d+) peak=(\d+) sha256=([0-9a-f]{64})',report)
require([r[0] for r in rows]==['replay.wav','silent.wav','repeat.wav'],'missing app measurements')
for name,frames,peak,actual in rows:
    ref=Path('control')/('silent.wav' if name=='silent.wav' else 'control.wav')
    with wave.open(str(ref)) as w:
        require((w.getnchannels(),w.getsampwidth(),w.getframerate(),w.getnframes())==(2,2,48000,168000),
                'bad PCM reference')
        pcm=array.array('h',w.readframes(168000))
    if sys.byteorder!='little':
        pcm.byteswap()
    expected=hashlib.sha256(ref.read_bytes()).hexdigest()
    print(f'{name} frames={frames} peak={peak} Android={actual} Windows={expected}')
    require(actual==expected and int(frames)==168000 and int(peak)==max(map(abs,pcm)),
            'WAV mismatch: '+name)
print('All three in-app WAV SHA-256 and peak measurements match the Windows controls.')
