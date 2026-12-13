#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Synthetic parser checks only, not evidence of device playback."""
import sys
from pathlib import Path
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from verify_keys import audit,sessions,CRITICAL

SHA='1'*64
def sample():
    text=['KEYS_APP uid=10126 cap=0 pid=30 target=35 native=readonly']
    text+=['KEYS_FILE '+digest+'  '+path for path,digest in {**CRITICAL,'work/keys.exe':SHA}.items()]
    text+=['CHILD KEYS_LAUNCHER pid=31 uid=10126 cap=0 context=u:r:untrusted_app:s0:c1',
           'CHILD KEYS_BOX pid=32 uid=10126 cap=0',
           'CHILD KEYS_PROCESSOR name=Dexed id=ABCDEF019182FAEB4447534244657864 version=1.1.1',
           'KEYS_OUTPUT rate=48000 block=256 channels=2 buffer=1536 performance=0 volume=4',
           'KEYS_READY seq=4 played=1024 route=2',
           'KEYS_RECT left=2 top=100 width=960 height=960 base=60']
    for n,(key,c,g) in enumerate([(60,.1,.001),(60,0,0),(67,.001,.1),(67,0,0)],1):
        edge=f'pointer=3 key={key} velocity={110 if n%2 else 0} eventUs={n*100}'
        text+=[f'KEYS_TOUCH {edge} accepted=true',
               f'KEYS_ACK seq={n*100} {edge} replyUs={n*100+1} played={n*25600-512}',
               f'KEYS_PCM first={n*100+(4 if n%2 else 36)} frames=4096 voices={n%2} peak={max(c,g)} '
               f'C4={c} G4={g} E4=0 played={n*25600-512+5000} underruns=0']
    text+=['KEYS_END packets=500 events=4 played=124000 underruns=3 route=2',
           'KEYS_CLOSED status=0','CHILD KEYS_CLOSE_OK','CHILD KEYS_EXIT pid=32 status=0']
    return '\n'.join('I/AyaoriKeys( 30): '+line for line in text)+'\n'

class AuditTest(unittest.TestCase):
    def test_session_boundary(self):
        items=list(sessions(sample()*2))
        self.assertEqual(len(items),2)
        self.assertEqual(audit(items[0],SHA)['underruns'],3)
    def test_reject(self):
        for old,new in [('C4=0.1','C4=0'),('peak=0.1','peak=nan'),('peak=0 ','peak=0.02 '),
                        ('first=104','first=102'),('played=55688','played=1'),('cap=0','cap=1'),
                        ('KEYS_TOUCH','KEYS_OTHER'),('seq=200','seq=100'),('KEYS_CLOSED','MISSING'),
                        ('eventUs=300','eventUs=400'),('KEYS_CLOSE_OK','MISSING'),('1.1.1','1.0'),
                        ('route=2','route=0'),(SHA,'2'*64),('BOX pid=32','BOX pid=33')]:
            with self.subTest(old=old),self.assertRaises((ValueError,KeyError)):
                audit(next(sessions(sample().replace(old,new,1))),SHA)

if __name__=='__main__':
    unittest.main()
