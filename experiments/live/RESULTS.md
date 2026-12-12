# What the compatibility lab has demonstrated

These are **separate experiments**, not a list of supported plug-ins.
They run outside Ayaori's main process. Do not copy their synchronous
pipes into a device callback. The Android package is a single-test lab
on a fresh AVD, not a released DAW or a way to load untrusted plug-ins.
Separate processes under one app UID are not a security sandbox.

## Real device path, virtual hardware

[Android recovery rehearsal](https://github.com/Nyan33/ayaori/actions/runs/49019096604)
ran a Windows x64 Dexed 1.1.1 VST3 on the AOSP Android 13 ARM64 emulator.
The app targeted API 35. The shell installer was UID 2000, not root.
The app, its launcher and the Box64 processes reported app UID 10126 and
zero effective capabilities; the device reported SELinux Enforcing.

1. Loading a missing module failed before processor creation.
2. A second process rendered a silent batch and then intentionally received
   no next command. The watchdog ended the stalled exchange.
3. A fresh worker in the same app rendered 196,608 stereo frames at
   48 kHz. Before output trim the PCM matched the Windows reference:
   `51ca92e49fcc8cf058517ba9ab77c6d16f845f9a8d472a3c9270c7fc080283fe`.
4. The independent QEMU sound-card recording contained C4, 640 ms of quiet,
   then G4. Each attack matched nine 2,048-frame windows. This fixture
   used 4× monitor trim on Android, a 16,384-frame AudioTrack buffer,
   device type 2 and **two underruns**. No phone latency claim.

The old artifact's short WAV crop ends before the full measured quiet
tail. Its full-capture JSON and cropped file are **not interchangeable**.
New runs retain the nearest quiet interval; a long gap can instead produce
two separate clips. This run used the DSP-only path, not an editor.

## Real editor path, desktop hardware

[Windows x64 and Linux x86_64 Wine controls](https://github.com/Nyan33/ayaori/actions/runs/49025870442)
used identical input twice, an unchanged control, and a real plug-in
gesture. These controls read the worker PCM, not a physical output device.

| Instrument | Before | After the edit | New component, no new edit |
| --- | --- | --- | --- |
| Dexed 1.1.1, Mono Mode | C4 + G4 | C4 | C4 |
| Note Expression Synth, Bypass Note Expression | C4 | G4 | G4 |

The SDK sample was rebuilt from pinned source on Windows. The separate
Wine desktop test used Dexed with XTEST input at (286, 551) on a private
Xvfb with no GLX. Each replacement component processed 448 blocks without
the host injecting a single parameter. The real Mono Mode checkbox and
the voice both need to survive recall; passing only one is not enough.

## Android window path

The first app-private X11 test and the diagnostic Win32 probe are not the
VST3 editor. [A prior Wine desktop run](https://github.com/Nyan33/ayaori/actions/runs/49013150909)
even printed a desktop message loop with an invalid window handle. The
runner now rejects that trace before letting the client proceed.
[An independent installation failure](https://github.com/Nyan33/ayaori/actions/runs/49021515603)
lost Android's system server before the app started. That is not evidence
of a plug-in crash.

[The next signed APK](https://github.com/Nyan33/ayaori/actions/runs/49024386986)
installed on the first attempt. On Android the real Dexed IPlugView
attached at 866 × 674 and 583,590 Win32 client pixels matched the private
X11 display. AudioTrack moved and nine windows of the initial C4 + G4
chord reached QEMU. **No edit was confirmed**: Android's own System UI
ANR dialog obscured the control at (134, 493). This was a failed run.

[A guarded retry](https://github.com/Nyan33/ayaori/actions/runs/49029959441)
selected the standard Wait action once on that exact Android 13 System UI
dialog. Focus returned briefly and was lost during screencap. The driver
stopped without sending an editor tap. The last event buffer also contained
an earlier com.android.phone ANR. Neither trial proves an Android edit.

The host-only driver now **never interacts with system dialogs**. It watches
untouched `events` and `system` buffers from boot, requires a stable resolved
Home window before transfer and launch, and checks the same foreground
Proof window on either side of screencap. An ANR in any process, loss of
the observer, unexpected focus or unacknowledged input blocks the test.
Failed captures remain diagnostics, never the official before/after pair.
The optional `[stock 34]` trial uses the Google AOSP 14 ARM64 default r04
image, three vCPUs and 3072 MiB. This is a different virtual test setup,
not an app change, a performance claim or an Android 14 pass.

The integrated lane requires a real compositor capture, a touch that lands
on that same visible control, VST3 callbacks, a matching repaint, a moving
AudioTrack, a second audible attack with **unchanged** input notes,
detach/reopen and state restoration. A desktop pass is never counted as
an Android pass.

## Checking a private evidence directory

Use the lab sources from the same commit, not a Windows artifact placed in
the Android folder. A read-only identity check reassembles Android log
chunks and checks PID, UID, capabilities and digests, including the actual
installed Box64 and PE modules. This detects mixed or truncated evidence;
it does not authenticate a deliberately rewritten archive.

```sh
# For the DSP recovery run above. It predates the signed launcher profile.
python3 -B experiments/live/runtime_evidence.py "$EVIDENCE" --recovery
python3 -B experiments/live/dexed_evidence.py "$EVIDENCE" --recovery

# For a current signed, integrated Android editor run:
python3 -B experiments/live/runtime_evidence.py "$EVIDENCE" --window --launcher
python3 -B experiments/live/gui_status.py "$EVIDENCE"
python3 -B experiments/live/check_integrated.py "$EVIDENCE" --monitor
```

The first identity check does not imply a functioning GUI or valid audio.
The monitor verdict requires controller and stream traces, compositor
coordinates, independently detected pitches and three quiet intervals.
Only the latter two report scripts for DSP/duplex write JSON summaries;
run them on a copy if the downloaded evidence must stay unchanged.
See [how to build and select each profile](README.md). Never publish the
assembled package, private signing key, Wine prefix or plug-in binaries.
