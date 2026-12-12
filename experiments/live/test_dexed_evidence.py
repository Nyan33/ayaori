# SPDX-License-Identifier: GPL-3.0-only
"""Synthetic evidence parser checks; never count these as Android results."""
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from dexed_evidence import IDENTITY, MODULE_HASH, MODULE, verify


class DeviceEvidence(unittest.TestCase):
    def setUp(self):
        tmp=TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.d=Path(tmp.name)
        hashes=f"{'e'*64}  stream.exe\n{MODULE_HASH}  {MODULE}\n"
        (self.d/"workers.sha256").write_text(hashes)
        (self.d/"package.log").write_text(" userId=10126\n maxSdk=35 targetSdk=35\n")
        (self.d/"device.log").write_text("arm64-v8a\nEnforcing\n")
        (self.d/"dexed-windows.json").write_text(json.dumps({
            "fixture":IDENTITY, "silence":{"peak":0}, "notes":{"peak":4385, "sha256":"c"*64, "trimmed_sha256":"d"*64}}))
        (self.d/"android-audio.json").write_text(json.dumps({
            "sample_rate_hz":48000, "verified":True, "notes":[{"note":"C4"},{"note":"G4"}],
            "longest_quiet_spans_ms":[128,384,1000]}))
        (self.d/"launch.log").write_text("""AyaoriProof: DEXED_DSP_ONLY no plugin window requested
AyaoriProof: MISSING_REJECTED
AyaoriProof: BLOCKED_PIPE_STOPPED
AyaoriProof: TRACK_READY stream rate=48000 frames=8192 musicVol=9
AyaoriProof: SEND C seq=8 played=23000
AyaoriProof: SEND - seq=20 played=73000
AyaoriProof: SEND G seq=28 played=105000
AyaoriProof: SEND - seq=40 played=160000
AyaoriProof: TRACK_TRIM gain=4 peak=17540 sha256="""+"d"*64+"""\nAyaoriProof: TRACK_END played=196608 underruns=3 route=2 sha256="""+"c"*64+"\nAyaoriProof: TEST_OK\n")
        for name,pid in (("app",88),("missing",44),("idle",66)):
            text="SELinux context: u:r:untrusted_app:s0:c1,c2\n"+hashes
            for role,n in (("app",33),("launcher",pid-1),("box",pid)):
                text+=f"{role} PID={n}\nUid:\t10126\t10126\t10126\t10126\nGid:\t10126\nCapEff:\t0000\n"
            if name=="missing":
                text+="FAIL: VST3 module load: expected missing file\n"
            else:
                text+=IDENTITY+"\nIAudioProcessor ready, realtime F32 stereo 48000 Hz, 256 frames\n"
            if name=="app":
                text+="""LIVE cmd=C batch=8 pitch=60 bypass=0
LIVE cmd=- batch=20 pitch=0 bypass=0
LIVE cmd=G batch=28 pitch=67 bypass=0
LIVE cmd=- batch=40 pitch=0 bypass=0
STREAM_END batches=48 process=768 events=4
"""
            text+=f"STREAM_EXIT pid={pid} status={int(name!='app')}\n"
            (self.d/(name+".log")).write_text(text.replace("\n","\r\n"))

    def test_device(self):
        self.assertTrue(verify(self.d)["matches_windows_pcm"])
        self.assertEqual(verify(self.d,True)["previous_workers"],[44,66])

    def test_rejection(self):
        for name,old,new in (
            ("device.log","Enforcing","Permissive"),("idle.log","CapEff:\t0000","CapEff:\t0001"),
            ("idle.log","10126","10127"),("missing.log","status=1","status=0"),
            ("app.log","pitch=67","pitch=66"),("app.log",MODULE_HASH,"x"*64),
            ("launch.log","played=73000","played=23000"),("launch.log","played=196608","played=196607"),
            ("launch.log","peak=17540","peak=0"),("launch.log","BLOCKED_PIPE_STOPPED","STOPPED"),("launch.log","TEST_OK","TEST_FAILED"),
            ("android-audio.json",'"verified": true','"verified": false'),
            ("android-audio.json",'"G4"','"C4"')):
            path=self.d/name
            original=path.read_text()
            self.assertIn(old,original)
            path.write_text(original.replace(old,new,1))
            with self.assertRaises(ValueError,msg=(name,old)):
                verify(self.d,True)
            path.write_text(original)


if __name__=="__main__":
    unittest.main()
