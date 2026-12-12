# SPDX-License-Identifier: GPL-3.0-only
import io
import itertools
from pathlib import Path
import tempfile
import unittest
import zipfile
from launch_profile import ASSET, KEYS, MODES, select, verify


class Launch(unittest.TestCase):
    def test_selectors(self):
        found=set()
        for bits in itertools.product(("false","true"),repeat=len(KEYS)):
            selectors=dict(zip(KEYS,bits))
            try:
                mode=select(selectors)
            except ValueError:
                continue
            self.assertNotIn(mode,found)
            found.add(mode)
        self.assertEqual(len(found),7)
        self.assertEqual(select({}),"SYNTH_PAIR")
        self.assertEqual(select({"DEXED":"true","RECOVERY":"true"}),"DEXED_RECOVERY")
        for bad in ({"DEXED":"1"},{"DEXED":"true","INTEGRATED":"true"},{"DEXED_WINDOW":"true"},
                    {"INTEGRATED":"true","GUI_ONLY":"true"},{"RECOVERY":"true"}):
            with self.assertRaises(ValueError):
                select(bad)

    def test_inventory(self):
        # Tiny non-executable ZIP entries test selection, never the plug-in.
        for mode in MODES.values():
            with tempfile.TemporaryDirectory() as tmp:
                apk=Path(tmp)/"test.apk"
                dexed=mode.startswith("DEXED_")
                gui=mode not in ("DEXED_DSP","DEXED_RECOVERY")
                name="Dexed" if dexed else "note-expression-synth"
                inner=io.BytesIO()
                with zipfile.ZipFile(inner,"w") as payload:
                    payload.writestr(f"work/{name}.vst3/Contents/x86_64-win/{name}.vst3",b"fixture")
                    if not dexed or gui:
                        payload.writestr("work/editor.exe",b"editor")
                    if not dexed or not gui:
                        payload.writestr("work/stream.exe",b"stream")
                with zipfile.ZipFile(apk,"w") as package:
                    package.writestr(ASSET,mode)
                    package.writestr("assets/payload.zip",inner.getvalue())
                    package.writestr("lib/arm64-v8a/libayaoribox.so",b"box")
                    if gui:
                        package.writestr("lib/arm64-v8a/libayaorixvfb.so",b"server")
                        package.writestr("lib/arm64-v8a/libayaorix11probe.so",b"x11")
                verify(apk,mode)
                with self.assertRaises(ValueError):
                    verify(apk,"DEXED_LIVE" if mode!="DEXED_LIVE" else "SYNTH_LIVE")
                with zipfile.ZipFile(inner,"a") as payload:
                    payload.writestr("work/wrong.exe",b"bad")
                corrupt=Path(tmp)/"bad.apk"
                with zipfile.ZipFile(apk) as a, zipfile.ZipFile(corrupt,"w") as b:
                    for p in a.namelist():
                        b.writestr(p,inner.getvalue() if p=="assets/payload.zip" else a.read(p))
                with self.assertRaises(ValueError):
                    verify(corrupt,mode)


if __name__=="__main__":
    unittest.main()
