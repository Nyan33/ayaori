# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the Android launcher handshake in reference Wine on a private Xvfb.

This is an x86_64 diagnostic, not Android proof. Nothing from the assembled
plug-in or prefix should be placed in the uploaded evidence directory.
"""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from integrated import check, drive


def until(predicate, process, stage):
    limit = time.monotonic()+35
    while time.monotonic() < limit and process.poll() is None:
        if predicate():
            return
        time.sleep(.05)
    raise RuntimeError(f"{stage} timed out or worker exited: {process.poll()}")


def run(host, plugin):
    dexed = plugin.name=="Dexed.vst3"
    name = "Dexed.vst3" if dexed else "note-expression-synth.vst3"
    size = (1024,768) if dexed else (640,480)
    mode = "--android-dexed-live" if dexed else "--android-live"
    wine = os.environ["WINELOADER"]
    prefix = Path(os.environ["WINEPREFIX"]).resolve()
    drive_w = prefix/"dosdevices/w:"
    check(not os.path.lexists(drive_w), "W: already in use")
    log = Path("client.log")
    desktop_log = Path("desktop.log")
    with tempfile.TemporaryDirectory(dir=os.environ["RUNNER_TEMP"]) as folder:
        work = Path(folder)
        (work/name).symlink_to(plugin, target_is_directory=True)
        drive_w.symlink_to(work, target_is_directory=True)
        desktop = None
        try:
            # The Android VM cannot auto-start Explorer from a guest process.
            # Exercise the explicit second client, not Wine's auto-launch.
            env = dict(os.environ)
            env["WINEDLLOVERRIDES"] += ";explorer.exe=d"
            with log.open("wb") as stream, desktop_log.open("wb") as desk, subprocess.Popen(
                [wine, host, "W:\\"+name, mode],
                stdout=subprocess.PIPE, stdin=subprocess.PIPE, stderr=stream, env=env) as editor:
                deadline = threading.Timer(185, editor.kill)
                deadline.start()
                try:
                    until(lambda: (work/"editor.waiting").is_file(), editor, "editor waiting")
                    desktop = subprocess.Popen(
                        [wine, r"C:\windows\system32\explorer.exe", f"/desktop=Default,{size[0]}x{size[1]},x11"],
                        stdin=subprocess.DEVNULL, stdout=desk, stderr=subprocess.STDOUT,
                        env=dict(os.environ, WINEDEBUG="fixme-all,+explorer"))
                    until(lambda: b"desktop message loop starting" in desktop_log.read_bytes(),
                          desktop, "Explorer message loop")
                    (work/"desktop.ready").write_text("ready\n")

                    def tap():
                        until(lambda: b"DUPLEX_ARMED" in log.read_bytes(), editor, "audio warmup")
                        target = re.search(rb"EDITOR_READY .* desktopX=(\d+) desktopY=(\d+)", log.read_bytes())
                        check(target is not None, "no live control coordinates")
                        x, y = map(int, target.groups())
                        check(0 <= x < size[0] and 0 <= y < size[1], "off-screen tap")
                        print("XTEST_TAP", x, y)
                        subprocess.run(["xdotool", "mousemove", str(x), str(y), "click", "1"],
                                       timeout=8, check=True)

                    report = drive(editor, False, on_armed=tap, exit_timeout=110, dexed=dexed)
                    trace = log.read_text(errors="replace")
                    parameter = "5"
                    if dexed:
                        match = re.search(r"^DEXED_CONTROLLER params=[1-9]\d* mono_id=(\d+)$",trace,re.M)
                        check(match is not None, "missing real Mono Mode parameter")
                        parameter = match[1]
                    for marker in ("WIN32_AWAIT_DESKTOP ", "WIN32_DESKTOP ", "WIN32_WINDOW_OK ",
                                   "VST_VIEW_ATTACHED ", f"beginEdit id={parameter}", f"performEdit id={parameter} normalized=1",
                                   f"endEdit id={parameter}", "EDITOR_OK parameter=", "REOPEN_OK normalized=1",
                                   "VST_VIEW_REMOVED cycle=2", "STATE_CAPTURED processor_bytes=",
                                   "VST_SESSION_CLOSED original", "RECALL_CONFIGURED ",
                                   f"STATE_RECALLED id={parameter} before=0 after=1 ",
                                   "RECALL_END batches=28 process=448 ", "VST_SESSION_CLOSED restored", "VST_MODULE_RELEASED", "VST_HOST_CLOSED"):
                        check(marker in trace, f"missing {marker}")
                    Path("desktop.json").write_text(json.dumps(report,indent=2)+"\n")
                    print("WINE_DESKTOP_DUPLEX_OK", json.dumps(report))
                finally:
                    deadline.cancel()
                    if editor.poll() is None:
                        editor.kill()
        finally:
            if desktop is not None:
                if desktop.poll() is None:
                    desktop.terminate()
                try:
                    desktop.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    desktop.kill()
                    desktop.wait(timeout=10)
            for path in (log, desktop_log):
                if path.exists():
                    print(path.read_text(errors="replace")[-2000:])
            for name in ("editor-before.bmp", "editor-after.bmp", "editor-reopened.bmp", "editor-restored.bmp"):
                shot = work/name
                if shot.is_file() and not shot.is_symlink() and shot.stat().st_size <= 3_145_728:
                    shutil.copyfile(shot, name)
            drive_w.unlink()


if __name__ == "__main__":
    run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
