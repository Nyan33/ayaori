# SPDX-License-Identifier: GPL-3.0-only
"""Synthetic trace checks only, not a substitute for Android."""
import unittest
from check_integrated import verify

EDITOR = """EDITOR_READY name=Note Expression Synth width=380
IAudioProcessor ready, realtime F32 stereo 48000 Hz, 256 frames
LIVE cmd=N batch=8 pitch=67 bypass=0
DUPLEX_ARMED batches=14
LIVE cmd=- batch=20 pitch=0 bypass=0
endEdit id=5
LIVE cmd=N batch=308 pitch=67 bypass=1
LIVE cmd=- batch=320 pitch=0 bypass=1
STREAM_END batches=328 process=5248 events=6
DUPLEX_END batches=328
VST_VIEW_REMOVED cycle=1
"""
LAUNCH = """AyaoriProof: INTEGRATED same UI-enabled VST3 instance
AyaoriProof: TRACK_READY stream rate=48000 frames=8192 musicVol=9
AyaoriProof: SEND N seq=8 played=23000
AyaoriProof: TRACK_ARMED seq=13 played=49000
AyaoriProof: FRAME_BEFORE x=20 y=55
AyaoriProof: SEND - seq=20 played=78000
AyaoriProof: TRACK_EDIT seq=300 played=1210000 bypass=1
AyaoriProof: SEND N seq=308 played=1254000
AyaoriProof: SEND - seq=320 played=1300000
AyaoriProof: TRACK_END played=1343488 underruns=2 route=2 sha256=""" + "b"*64 + "\n"


class Traces(unittest.TestCase):
    def test_valid(self):
        self.assertEqual(verify(EDITOR,LAUNCH)["second_note_batch"], 308)

    def test_reject(self):
        for old,new in (("pitch=67","pitch=60"),("bypass=1","bypass=0"),("endEdit","beginEdit"),
                        ("5248","5247"),("batches=14","batches=13"),("cycle=1","cycle=2")):
            with self.assertRaises(ValueError):
                verify(EDITOR.replace(old,new),LAUNCH)
        for old,new in (("seq=300","seq=299"),("1210000","48000"),("1343488","1343487"),
                        ("route=2","route=none"),("SEND N","SEND C"),("FRAME_BEFORE","FRAME_AFTER")):
            with self.assertRaises(ValueError):
                verify(EDITOR,LAUNCH.replace(old,new))
        with self.assertRaises(ValueError):
            verify(EDITOR,LAUNCH+LAUNCH)


if __name__ == "__main__":
    unittest.main()
