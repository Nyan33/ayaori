# SPDX-License-Identifier: GPL-3.0-only
"""Tests of diagnostics only; synthetic inputs do not exercise Android."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from gui_status import stages


class Stages(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.d = Path(tmp.name)
        (self.d / "device.log").write_text("arm64-v8a\nEnforcing\n")
        (self.d / "package.log").write_text("userId=10126\ntargetSdk=35\n")
        self.base = "SELinux context: u:r:untrusted_app:s0\n"
        for role in ("app", "launcher", "server", "desktop", "box"):
            self.base += f"{role} PID=100\nUid:\t10126\t10126\t10126\t10126\nCapEff:\t00000000\n"
        self.x = "X11_OK uid=10126 screen=640x480 xtest=2.2 win=2097153 pixel=ffffff\n"
        self.gdi = self.x + "WINE_DESKTOP_READY\nWIN32_WINDOW_OK x=1 y=2 left=158249 right=a631c3\n"
        self.module = self.gdi + "UI processor: 41466D9BB0654576B641098F686371B3\n"
        self.attached = self.module + "VST_VIEW_ATTACHED width=380 height=420\n"
        self.frame = self.attached + "EDITOR_READY name=Note Expression Synth width=380 height=420 desktopX=3\n"
        self.end = "EDITOR_OK parameter=Bypass_Note_Expression id=5 before=0 after=1 changedCheckboxPixels=52\n"
        self.edit = "beginEdit id=5\nperformEdit id=5 normalized=1\nendEdit id=5\n"

    def stage(self, log, launch=""):
        (self.d / "editor.log").write_text((self.base + log).replace("\n", "\r\n"))
        (self.d / "launch.log").write_text(launch)
        return stages(self.d)["first_unconfirmed"]

    def test_device(self):
        self.assertEqual(stages(self.d)["first_unconfirmed"], "app-or-incomplete-trace")
        self.assertEqual(self.stage(""), "x11")
        self.base = self.base.replace("10126", "10199", 1)
        self.assertEqual(self.stage(self.frame), "app-or-incomplete-trace")
        self.base = self.base.replace("10199", "10126").replace("00000000", "00000001", 1)
        self.assertEqual(self.stage(self.frame), "app-or-incomplete-trace")

    def test_anr_before_or_during_launch(self):
        (self.d/"package.log").write_text(" appId=10126\ntargetSdk=35\n")
        self.assertEqual(self.stage(self.frame),"android-input")
        for record in ("I am_anr  : [0,581,com.android.phone]", "E ActivityManager: ANR in dev.ayaoriqa"):
            (self.d/"anr.log").write_text(record+"\n")
            self.assertEqual(self.stage(self.frame),"android-anr")
            self.assertFalse(stages(self.d)["gates"]["clean_exit"])
            (self.d/"package.log").unlink(missing_ok=True)
            self.assertEqual(stages(self.d)["first_unconfirmed"],"android-anr")

    def test_framework_blocker_precedes_wine(self):
        (self.d/"start.log").write_text("Error\n")
        self.assertEqual(stages(self.d)["first_unconfirmed"],"android-launch")
        (self.d/"package.log").unlink()
        (self.d/"readiness.log").write_text("PackageManager snapshot: 581 absent\n")
        self.assertEqual(stages(self.d)["first_unconfirmed"],"android-readiness")
        (self.d/"install-1.log").write_text("Failure calling service package: Broken pipe\n")
        self.assertEqual(stages(self.d)["first_unconfirmed"],"android-package-install")

    def test_avd_obstruction_retains_a_diagnostic_not_a_pass(self):
        (self.d/"input.log").write_text("AVD_INPUT_BLOCKED before\n")
        (self.d/"preview.log").write_text(self.base+self.frame)
        report=stages(self.d)
        self.assertEqual(report["first_unconfirmed"],"android-foreground-or-touch")
        self.assertTrue(report["gates"]["editor_ready"])
        self.assertFalse(report["gates"]["clean_exit"])

    def test_explorer_loop_without_desktop(self):
        for hwnd in ("00000000C0000005","0xc0000005","0000000000000000"):
            log = self.x+"WINE_DESKTOP_READY\ndesktop message loop starting on hwnd "+hwnd+"\n"
            self.assertEqual(self.stage(log),"wine-desktop-invalid")
            self.assertFalse(stages(self.d)["gates"]["wine_loop"])
        self.assertEqual(self.stage(self.x+"WINE_DESKTOP_READY\nWINE_DESKTOP_JOIN_TIMEOUT\n"),
                         "wine-desktop-join")
        self.assertEqual(self.stage(self.x+"desktop message loop starting on hwnd 0000000000010020\n"),
                         "win32-or-module")
        self.assertTrue(stages(self.d)["gates"]["wine_loop"])

    def test_partial(self):
        self.assertEqual(self.stage(self.x + "failed to create desktop window\n"), "wine-desktop")
        self.assertEqual(self.stage(self.gdi), "vst-module")
        self.assertEqual(self.stage(self.x + "WINE_DESKTOP_READY\n"
                                    "UI processor: 41466D9BB0654576B641098F686371B3\n"
                                    "EDITOR_FAILED: CreateWindow\n"), "win32-window")
        self.assertEqual(self.stage(self.module), "vst-attach")
        self.assertEqual(self.stage(self.attached), "vst-paint")
        self.assertEqual(self.stage(self.frame), "android-input")

    def test_dexed_is_not_the_sample(self):
        tap = "AyaoriProof: DEXED_WINDOW real JUCE controller\nAyaoriProof: TAP_SENT x=2 y=3\n"
        self.assertEqual(self.stage(self.frame + self.edit + self.end, tap), "x11")
        dx = (self.frame.replace("640x480", "1024x768")
              .replace("41466D9BB0654576B641098F686371B3", "ABCDEF019182FAEB4447534244657864")
              .replace("Note Expression Synth", "Dexed").replace("380", "866").replace("420", "674"))
        point = "DEXED_CONTROLLER params=2264 mono_id=1823063846\n"
        edit = (self.edit + self.end).replace("Bypass_Note_Expression", "Mono_Mode")
        self.assertEqual(self.stage(dx + point + edit, tap), "vst-parameter")
        edit = edit.replace("id=5", "id=1823063846")
        self.assertEqual(self.stage(dx + edit, tap), "vst-parameter")
        self.assertEqual(self.stage(dx + point + edit, tap), "android-capture")

    def test_requires_callbacks_and_repaint(self):
        tap = "AyaoriProof: TAP_SENT x=2 y=3\n"
        self.assertEqual(self.stage(self.frame + self.end, tap), "vst-parameter")
        self.assertEqual(self.stage(self.frame + self.edit + self.end.replace("52", "4"), tap), "vst-parameter")
        full = self.frame + self.edit + self.end
        self.assertEqual(self.stage(full, tap), "android-capture")
        for p in ("before", "after"):
            (self.d / ("vst3-android-" + p + ".png")).write_bytes(b"fixture" * 7)
        self.assertEqual(self.stage(full, tap), "worker-exit")
        self.assertIsNone(self.stage(full, tap + "AyaoriProof: EDITOR_EXIT=0\nAyaoriProof: TEST_OK\n"))


if __name__ == "__main__":
    unittest.main()
