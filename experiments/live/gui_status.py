# SPDX-License-Identifier: GPL-3.0-only
"""Separate the stages of the Android VST3 probe, including failed runs.

A diagnostic report is not an alternative to the mandatory replay.sh gates.
Call this against a downloaded live-evidence directory, not the Windows artifact.
"""
import json
from pathlib import Path
import re
import sys


def read(folder, name):
    f = folder / name
    return f.read_text(errors="replace") if f.is_file() else ""


def has(log, pattern):
    return re.search(pattern, log, re.M) is not None


# Android 14 renamed the package dump field from userId to appId.
# The probe runs only on user 0 and still compares all four live UIDs.
UID_LINE = r"^[ \t]*(?:appId|userId)=(1\d{4})[ \t]*$"
ANR_LINE = r"(?:^|\s)(?:am_anr\s*:|ActivityManager\s*:\s*ANR in )"


def stages(folder):
    editor = read(folder, "editor.log")
    anr = has(read(folder, "anr.log"), ANR_LINE)
    blocked = anr or has(read(folder, "input.log"), r"^AVD_INPUT_BLOCKED ")
    if blocked and not editor:
        editor = read(folder, "preview.log")
    launch = read(folder, "launch.log")
    device = read(folder, "device.log")
    package = read(folder, "package.log")
    matches = list(re.finditer(UID_LINE, package, re.M))
    uid = matches[0] if len(matches) == 1 else None
    sandbox = bool(uid and has(device, r"^Enforcing$") and has(device, r"^arm64-v8a$") and
                   has(editor, r"^SELinux context: u:r:untrusted_app:") and
                   has(package, r"\btargetSdk=35\b"))
    # Producers guard /proc/<pid>/status and fail if processes don't share
    # the app identity. Recheck their evidence rather than trusting TEST_OK.
    roles = re.findall(r"^(app|launcher|server|desktop|box) PID=\d+\s*\n"
                       r"Uid:\s*([0-9 \t]+)\n(?:Gid:[^\n]*\n)?CapEff:\s*([a-fA-F0-9]+)\s*$",
                       editor, re.M)
    valid = set()
    for role, ids, caps in roles:
        if uid and ids.split() == [uid.group(1)] * 4 and int(caps, 16) == 0:
            valid.add(role)
        else:
            sandbox = False
    sandbox = sandbox and {"app", "launcher"}.issubset(valid)
    dexed = "AyaoriProof: DEXED_WINDOW real JUCE controller" in launch
    screen = "1024x768" if dexed else "640x480"
    x11 = bool(sandbox and "server" in valid and has(editor, "^X11_OK uid=" +
               uid.group(1) + rf" screen={screen} xtest=\d+\.\d+ win=\d+ pixel=ffffff$"))
    bad_desktop = has(editor, r"(?i)desktop message loop starting on hwnd (?:0x)?0*(?:c0000005|0)\b"
                              r"|^WINE_DESKTOP_INVALID$")
    desktop = x11 and "desktop" in valid and not bad_desktop and (
        has(editor, "^WINE_DESKTOP_READY$") or "desktop message loop starting on hwnd" in editor)
    # This marker proves Win32 GDI, not plug-in pixels or a VST3 attach.
    win32 = x11 and "box" in valid and has(editor, "^WIN32_WINDOW_OK ")
    projection = win32 and has(launch, r"AyaoriProof: WIN32_X11_CONFIRMED x=\d+ y=\d+$")
    cls = "ABCDEF019182FAEB4447534244657864" if dexed else "41466D9BB0654576B641098F686371B3"
    name = "Dexed" if dexed else "Note Expression Synth"
    target = "Mono_Mode" if dexed else "Bypass_Note_Expression"
    # Match the parameter independently discovered in the real JUCE
    # controller. A trace from the other fixture cannot satisfy this gate.
    controller = re.search(r"^DEXED_CONTROLLER params=[1-9]\d* mono_id=(\d+)$", editor, re.M)
    param_id = controller[1] if dexed and controller else "5"
    module = x11 and "box" in valid and has(editor, rf"^UI processor: {cls}$")
    frame = module and has(editor, rf"^EDITOR_READY name={name} width=\d+ height=\d+ ")
    attached = module and (frame or has(editor, "^VST_VIEW_ATTACHED "))
    gesture = bool(frame and (not dexed or controller) and re.search(
        rf"^beginEdit id={param_id}\n(?:performEdit id={param_id} normalized=1\n)+endEdit id={param_id}\n",
        editor, re.M))
    param = gesture and has(editor, rf"^EDITOR_OK parameter={target} id={param_id} "
                           r"before=0 after=1 changedCheckboxPixels=(?:[6-9]|[1-9]\d+)$")
    tap = frame and has(launch, r"AyaoriProof: TAP_SENT x=\d+ y=\d+$")
    screenshots = all((folder / f"vst3-android-{s}.png").is_file() and
                      (folder / f"vst3-android-{s}.png").stat().st_size > 32 for s in ("before", "after"))
    exited = not blocked and has(launch, r"AyaoriProof: EDITOR_EXIT=0$") and has(launch, r"AyaoriProof: TEST_OK$")
    before_surface = frame and has(launch, r"AyaoriProof: SURFACE_OK side=before matched=\d+ changed=0$")
    after_surface = param and has(launch, r"AyaoriProof: SURFACE_OK side=after matched=\d+ changed=[1-9]\d*$")
    reopen = (param and has(editor, "^VST_VIEW_REMOVED cycle=1$") and
              has(editor, "^REOPEN_OK normalized=1 ") and has(editor, "^VST_VIEW_REMOVED cycle=2$"))
    recall = (reopen and has(editor, r"^STATE_CAPTURED processor_bytes=[1-9]\d* controller_bytes=\d+$")
              and has(editor, rf"^STATE_RECALLED id={param_id} before=0 after=1 changed=[1-9]\d* drift=\d+$"))
    vulkan = bool(x11 and has(editor, "^VULKAN_XLIB_OK uid=" + uid.group(1) +
                     r" formats=[1-9]\d* device=llvmpipe"))
    flags = dict(sandbox=sandbox, x11=x11, vulkan_xlib=vulkan, wine_loop=desktop, win32_gdi=win32, win32_x11=projection,
                 ui_module=module, attached=attached, editor_ready=frame, android_tap=tap,
                 parameter_changed=param, capture_files=screenshots, surface_before=before_surface,
                 surface_after=after_surface, reopened=reopen, fresh_state=recall, clean_exit=exited)
    # Do not invent a root cause from a log line. The first missing stage
    # and direct error messages are independent signals.
    if anr:
        failure = "android-anr"
    elif not package and (read(folder,"install-1.log") or read(folder,"install-2.log")):
        failure = "android-package-install"
    elif not package and read(folder,"readiness.log"):
        failure = "android-readiness"
    elif not launch and read(folder,"start.log"):
        failure = "android-launch"
    elif blocked:
        failure = "android-foreground-or-touch"
    elif not sandbox:
        failure = "app-or-incomplete-trace"
    elif not x11:
        failure = "x11"
    elif bad_desktop:
        failure = "wine-desktop-invalid"
    elif has(editor, "^WINE_DESKTOP_JOIN_TIMEOUT$"):
        failure = "wine-desktop-join"
    elif has(editor, "^EDITOR_FAILED: CreateWindow$") and not win32:
        failure = "win32-window"
    elif not (win32 or module):
        if has(editor, r"WINE_DESKTOP_EXIT|failed to create desktop window|nodrv_CreateWindow"):
            failure = "wine-desktop"
        elif not desktop and not has(editor, r"^box PID="):
            failure = "wine-launch"
        else:
            failure = "win32-or-module"
    elif not module:
        failure = "vst-module"
    elif not attached:
        failure = "vst-attach"
    elif not frame:
        failure = "vst-paint"
    elif not tap:
        failure = "android-input"
    elif not param:
        failure = "vst-parameter"
    elif not screenshots:
        failure = "android-capture"
    elif not exited:
        failure = "worker-exit"
    else:
        failure = None
    errors = []
    for line in editor.splitlines() + launch.splitlines():
        if re.search(r"X11_FAIL|XKB: Failed|Linking lock file|Bad system call|WINE_DESKTOP_EXIT|"
                     r"WINE_DESKTOP_INVALID|WINE_DESKTOP_JOIN_TIMEOUT|VULKAN_FAIL|VULKAN_PROBE_FAILED|WIN32_FAILED|EDITOR_FAILED|VST_STAGE|XWD error|TAP_FAILED|"
                     r"failed to create desktop window|nodrv_CreateWindow|Error initializing native "
                     r"libfontconfig|:err:d3d:|:err:d2d:|:err:vulkan:|:err:x11drv:|: TEST_FAILED", line):
            line = re.sub(r"\x1b\[[0-9;]*m", "", line)
            if line not in errors:
                errors.append(line[:320])
    return {"instrument": name, "gates": flags, "first_unconfirmed": failure, "messages": errors[-20:]}


if __name__ == "__main__":
    if len(sys.argv) != 2 or not Path(sys.argv[1]).is_dir():
        raise SystemExit("usage: python3 gui_status.py path/to/live-evidence")
    print(json.dumps(stages(Path(sys.argv[1])), indent=2))
