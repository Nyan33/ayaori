# SPDX-License-Identifier: GPL-3.0-only
"""Interactive block pull from the separate Windows VST3 process. No audio device here."""
import hashlib
import struct
import subprocess
import sys
import time
from pathlib import Path

def check(ok,why):
    if not ok:
        raise RuntimeError(why)

host=Path(sys.argv[1]).resolve()
vst=Path(sys.argv[2]).resolve()
frames=4096
cmds={8:'C',20:'-',28:'G',40:'-'}
digest=hashlib.sha256()
with subprocess.Popen([host,vst],stdin=subprocess.PIPE,stdout=subprocess.PIPE) as p:
    try:
        check(p.stdout.read(8)==b'AYALIVE1','worker handshake')
        start=time.monotonic()
        for seq in range(48):
            cmd=cmds.get(seq,'.')
            time.sleep(max(0,start+seq*frames/48000-time.monotonic()))
            p.stdin.write(cmd.encode())
            p.stdin.flush()
            check(p.stdout.read(2)==bytes([seq,ord(cmd)]),'out-of-order response')
            block=p.stdout.read(frames*4)
            digest.update(block)
            peak=max(map(abs,struct.unpack('<8192h',block)))
            if seq in cmds:
                print(f'command={cmd} seq={seq} peak={peak} t={time.monotonic()-start:.3f}')
            if seq not in (20,40):
                check((100<peak<32767) if 8<=seq<20 or 28<=seq<40 else peak==0,'bad gate')
        p.stdin.write(b'q')
        p.stdin.flush()
        check(p.wait(timeout=15)==0,'worker exit')
    finally:
        if p.poll() is None:
            p.kill()
print('STREAM_OK',digest.hexdigest())
Path('stream.sha256').write_text(digest.hexdigest()+'\n')
