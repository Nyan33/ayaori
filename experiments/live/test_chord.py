# SPDX-License-Identifier: GPL-3.0-only
"""Acceptance tests for the monitor only. No PCM from here enters a device run."""
from array import array
import io
import json
from math import sin, pi
from pathlib import Path
from tempfile import TemporaryDirectory
from contextlib import redirect_stdout
import unittest
import wave

from measure import classify, measure, RATE, TARGET, WINDOW


def tone(freqs, level=240):
    return array("h", (round(level*sum(sin(2*pi*f*i/RATE) for f in freqs))
                       for i in range(WINDOW) for _ in range(2)))


class Chord(unittest.TestCase):
    def test_require_both_fundamentals(self):
        self.assertEqual(classify(tone(TARGET),True)[0],"P")
        self.assertNotEqual(classify(tone(TARGET))[0],"P")
        for freqs in ((TARGET[0],),(TARGET[1],),(TARGET[0],350.),(240.,TARGET[1]),(290.,370.)):
            self.assertNotEqual(classify(tone(freqs),True)[0],"P")
        self.assertNotEqual(classify(tone(TARGET,40),True)[0],"P")

    def test_keep_attack_and_decay_through_recorded_silence(self):
        # The previous 12-window crop discarded the end of Dexed notes.
        # Verify exact provenance and rerun the meter on the saved copy.
        c,g,p,z,release=(tone(n).tobytes() for n in
                         ((TARGET[0],),(TARGET[1],),TARGET,(),(710.,)))
        with TemporaryDirectory() as d, redirect_stdout(io.StringIO()):
            path=Path(d)/"qemu.wav"
            replay=Path(d)/"replay"
            replay.mkdir()
            for chord,first,last in ((False,c,g),(True,p,c)):
                raw=z*60+release*14+first*9+z*14+last*9+release*21+z*28
                with wave.open(str(path),"wb") as w:
                    w.setparams((2,2,RATE,0,"NONE","not compressed"))
                    w.writeframes(raw)
                measure(path,Path(d),chord)
                report=json.loads((Path(d)/"android-audio.json").read_text())
                self.assertEqual(report["saved_window_range"],[48,139])
                saved=Path(d)/"android-output.wav"
                with wave.open(str(saved),"rb") as w:
                    self.assertEqual(w.readframes(w.getnframes()),raw[48*WINDOW*4:139*WINDOW*4])
                measure(saved,replay,chord)
                self.assertTrue(json.loads((replay/"android-audio.json").read_text())["verified"])

    def test_order_and_silences(self):
        with TemporaryDirectory() as d, redirect_stdout(io.StringIO()):
            path=Path(d)/"qemu.wav"
            p,c,g,z=(tone(n).tobytes() for n in (TARGET,(TARGET[0],),(TARGET[1],),()))
            def check(first, second, gap=4):
                with wave.open(str(path),"wb") as w:
                    w.setparams((2,2,RATE,0,"NONE","not compressed"))
                    w.writeframes(z*4+first*8+z*gap+second*8+z*4)
                measure(path,Path(d),True)
            check(p,c)
            report=json.loads((Path(d)/"android-audio.json").read_text())
            self.assertTrue(report["verified"])
            self.assertEqual([x["note"] for x in report["notes"]],["C4+G4","C4"])
            for pair in ((p,p),(c,c),(c,p),(p,g),(g,c),(c,g),(p,c,0)):
                with self.assertRaises(SystemExit):
                    check(*pair)


if __name__=="__main__":
    unittest.main()
