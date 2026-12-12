# Instrument editor and live pull probe

[Verified results and limits](RESULTS.md) separate Android playback,
desktop controls, and the still-independent Android editor check.

This branch is separate from the [offline reference](https://github.com/Nyan33/ayaori/actions/runs/48986401703).
Public reference runs use a short-lived Windows artifact. After it expires,
use [the private source build](#private-source-build) or the independent
Dexed lane. No runtime, SDK, plug-in or combined APK is committed.
See ../enforcing/GAMENATIVE.md for provenance. That document's offline WAV
checks apply only to the baseline branch.

* Windows builds two new C++17 hosts against the pinned MIT Steinberg SDK.
  Both use the **same previously built VST3**, not a substitute instrument.
  The window job creates an HWND, attaches the actual editor, captures its
  screen pixels, clicks Bypass Note Expression with SendInput and checks
  both VST3 callbacks and the changed checkbox pixels. The separate stream
  worker control is paced, but has **no Windows device**.
* Android 13 or 14 ARM64 target 35 uses the same stream.exe, Wine and Box64,
  with no extra permissions. On demand, new note events control VST3
  kRealtime processing in 256-frame blocks. Each host pull returns just
  4096 stereo PCM16 frames over a pipe. The APK sends C4, release, G4,
  release as playback progresses and reports the pre-device hash,
  AudioTrack playback head, route and underruns. There is no WAV input,
  PCM export or bundled expected audio. The emulator's host QEMU
  sound device independently records the output; the job requires both pitches
  in order separated by quiet windows. Its recording is **not** the host's
  reference stream. Interruptions under software emulation are possible.
* Android runs the same GUI worker as Windows, but the click comes from
  Android's input system instead of Win32 SendInput. The display is a
  [private X11 server](../x11/README.md). Two projections of its actual
  framebuffer are shown in the Activity, on either side of the gesture.
  ADB takes the screenshots and delivers the tap. The gate requires
  ANDROID_WINDOW_OK, not merely a working X11 test or Windows screenshot.
  The UI and audio use different classes in the same VST3 binary:
  ProcessorWithUIController (41466D9B...) and Processor (6EE65CD1...).

For Android GUI diagnosis include `[android gui]` in the head commit message.
This selects the signed window-only profile and disables audio in
the AVD. The Windows worker reference still runs. This mode checks
the GUI, not Android playback. Push without that tag for both gates.

No claims about phone latency, stable real-time performance, arbitrary
plug-ins, production packaging or simultaneous editing and playback.

## Launcher and private package

For a change only to the Java launcher or the offline evidence checks,
`[launcher only]` runs the JVM, Python and shell checks and a permission-free
APK shell build. No Windows host, plug-in, Wine session, AVD or artifact
upload occurs in this lane. A successful job says nothing about playback.

This is a fixed, one-shot QA app for a **clean virtual device**. Choose
one profile before staging. The packaging step verifies the selected
instrument and workers against the actual signed payload, and the replay
checks them again before installing. The only entry point is the ordinary
**Ayaori VST3 Lab** launcher icon (MAIN/LAUNCHER). There are no switches
passed through intent extras, external paths, privileged services or UI
injection in the app. ADB still supplies the test tap through Android.
The app shows unpacking and startup status until an actual X11 frame is
available. Build a fresh app for a different test, and start with empty
app data every time. The combined APK is not a distributable product.

A boot property can survive an Android framework restart. Before the
large transfer the replay waits for the current system_server to report
user 0 in RUNNING_UNLOCKED and list packages consistently for at least
45 seconds. It checks again after transfer. A lost installation response
is retried at most once and only after confirming absence and service
failure. The 25-minute boot and 70-minute overall VM budgets are upper
bounds under TCG, not measurements on a phone. No service is disabled.

The one-click lab checks a complete contact, including the original
pointer, unchanged viewport and movement within Android touch slop.
A pinch, drag, relayout or cancellation cannot turn into a trailing tap.
The integrated test cross-checks the screen coordinate, the contact,
the X11 click and the plug-in control position.

## Interpreting a failed GUI run

Run python3 experiments/live/gui_status.py path/to/unpacked/live-evidence
to read the same phase report as CI. It distinguishes the app-private X11
self-test, Wine desktop, Win32 GDI, module load, view attachment, display,
Android input and parameter edit. The temporary two-color window is removed
**before** loading the VST; its pixels are independently sampled in Win32
and the Android activity. Neither that probe nor Wine's desktop trace counts
as plug-in success. A missing trace is not proof of a specific root cause.
The required Android input, callback, repaint and screenshot checks are
still authoritative. Failure reports and captures may not exist when setup
fails before the app starts.

For an optional rendering control use both commit tags [editor only]
and [wine check]. The same Windows executable and VST3 are run on a
Linux x86_64 host under distribution Wine, with software OpenGL, without GLX, and
without GLX using WineD3D over Mesa lavapipe Vulkan. Each pass has a private prefix and temporary X
display. This isolates an OpenGL dependency on that Wine build; it
does not prove an Android diagnosis, input path or working phone.

The Android Activity additionally compares at least 98% of the pixels of
the **entire** Win32 client against its own independent X11 read, and counts
changed X11 pixels in the checkbox. Only X11 supplies pixels to Android.
The same controller survives release of the first view and parent HWND.
A fresh IPlugView and HWND must show the changed checkbox; both views must
detach before the worker exits. This tests view lifetime, not app restart.

The integrated edit cases also capture the processor state and optional
controller state **after processing stops**. Each opaque stream is bounded
to 2 MiB, stays in memory and becomes read-only. The host destroys the
old component and controller, creates entirely new ones (switch initially
off), restores only via the VST3 state interfaces, and attaches a fresh
editor. It must report the changed value, paint the checked box and
detach without another gesture. STATE_RECALLED is independent of REOPEN_OK.
The worker must also terminate and release its components, unload the
module, close the COM apartment and exit with status zero. This is not
persistence across an app restart or an Ayaori project file.

### Can the editor affect sound, not just pixels?

A paired Windows control uses one **UI-enabled** component, not a second
headless instance hidden behind it. The main thread pumps the real VST3
window while a worker pulls 256-frame stereo blocks from that component.
This is opt-in lab code, not the DAW's audio callback.

Run from a fresh working directory on an interactive Windows desktop:

    python <src>/integrated.py <build>/editor.exe <bundle.vst3> --mode control
    python <src>/integrated.py <build>/editor.exe <bundle.vst3> --mode edit

Both runs request **the same two G4 notes**, each with -7 semitones of
VST3 note expression. The first run leaves the editor alone; expect C4/C4.
In the second, a real mouse click on "Bypass Note Expression" triggers
beginEdit/performEdit/endEdit. Only then may the worker forward parameter 5
on the next batch; expect C4/G4. The Python side never sends a parameter or
a second pitch. It checks the response order, normalized state, silence,
output spectrum, redraw and reopen. A Linux build of the standalone SDK
test instrument can also run the no-edit half via stream --mode headless.

AYAEDIT1 denotes the bounded lab pipe: '.', 'N' (G4 + tuning), '-' (off),
'q' (quit). A normal reply contains sequence u16le, command u8, applied
bypass u8 and 4096 stereo s16le frames at 48 kHz. A response reports only
what was passed into process(); the independent frequency test determines
whether the instrument honored the edit. The original AYALIVE1 standalone
protocol and its Windows reference hash stay unchanged.

### Did the replacement component restore the sound?

For an edited AYAEDIT1 stream, the driver can finish with 'r' instead of
'q'. This requests a single AYARCL01 pass after the first playback stops,
the component is **destroyed** and the replacement editor has detached.
For that replacement, activate **before** restoring state on the UI thread;
only then start processing. Dexed 1.1.1 clears its command queue in
[prepareToPlay](https://github.com/asb2m10/dexed/blob/v1.1.1/source/PluginProcessor.cpp).
Restoring first can leave Mono checked but the synth still polyphonic.

Use the same sequence, command and PCM framing as AYAEDIT1, restarting at
zero. Send 28 requests (N at 8, release at 20, otherwise '.'), then 'q'.
Each reply must report zero parameter writes. The worker rejects host
parameter delivery in this mode, even the SDK fixture's initial noise
setting. Expect 448 process calls and a **single** C4 from Dexed for the
C4+G4 dyad, or G4 from the SDK sample for G4 with -7 semitones of tuning.
The Android reader and independent Python control check attack pitches,
window counts, silence and sequence numbers, not just the checkbox.
This short post-restore probe is in memory only, after Android releases
AudioTrack; it is **not** a third attack on the virtual sound card.

### A second instrument, independent of the Steinberg sample

The opt-in [android dexed] lane tests the official Windows x64 VST3 from
[Dexed 1.1.1](https://github.com/asb2m10/dexed/releases/tag/v1.1.1)
([source and GPLv3 license](https://github.com/asb2m10/dexed/tree/v1.1.1)).
This lane requires neither the expiring SDK sample artifact nor an X server.
Only a temporary private runner downloads the official ZIP; dexed.py checks
both the archive and VST3 PE SHA-256 before use. Do not publish the package.

    python experiments/live/dexed.py fetch instrument
    python experiments/live/dexed.py run <build>/stream.exe instrument/Dexed.vst3

The Windows and x86_64 Wine controls each start two fresh processes, one
without any notes and one with C4 and G4. The Android Activity drives only
the two-note case, with no GUI. It verifies the real module, UID, stream
and playback head; the independent QEMU monitor still has to recognize
both attacks and the quiet spans. Compare the Windows and pre-device
hashes as evidence, not a byte-equality requirement on an FM instrument.
The host does not send the Steinberg sample's private parameter IDs to
Dexed. Library console output goes to a separate stream from binary PCM.
This lane makes no claim about the Dexed editor or arbitrary VST3s.

### Combined live editor on Android

Android's opt-in CI selector is [android live] [lavapipe] (not [android gui]).
It runs one UI processor and enables taps only after AudioTrack has played
past the first note onset. ADB taps the actual displayed control. The app
observes a changed reply on the still-moving AudioTrack before requesting
the identical note again. The replay gates the command sequence, controller,
two repaints, re-open and playback head independently of the QEMU recording.
Only a successful monitor check produces duplex.json. The tap may arrive in
the quiet interval during continuous playback; this is not proof of same-note
modulation or low latency. Standalone audio plus GUI remain separate by default.

### Failure handling and launcher controls

WorkerGuard covers both initial handshake and per-packet deadlines.
On timeout the controller first closes its command pipe so a blocked
worker can unwind, then bounds shutdown of the owned child. A fresh worker
is independent of the prior module. The JVM test rejects a missing VST3,
then deliberately deadlocks request/reply after one real silent block:
the instrument is unmodified, and this simulates a stuck channel, not a
crash in the plug-in. A new process must play, release and exit cleanly
after **each** case. On Android use [android dexed] [android recovery];
the final fresh process must reach the independently recorded device.

A Linux control with [editor only] [wine check] [wine desktop] also runs
the exact --android-live client mode on Xvfb without GLX. It disables
Wine's automatic Explorer for that one x86_64 client to exercise the
explicit second-client startup barrier, then uses external XTEST input.
It is not proof of Box64, Android permissions or a physical touch.

### Second editor control, independent of the Steinberg GUI

Run the Windows x64 probe on a clean profile with the 1.1.1 bundle above:

    <build>/editor.exe instrument/Dexed.vst3 --dexed-window

The opt-in [editor only] [android dexed] [dexed window] CI selectors run
Windows and desktop Wine only. Require a 1024x768 X display with no GLX
and no Wine Vulkan. Add [lavapipe] to request a second CPU Vulkan test;
both must then pass. Connect the JUCE controller and
processor via SDK connection proxies, discover the actual Mono Mode boolean
by title, click its switch in the plug-in, and require a controller gesture,
changed switch pixels, and retained state after removing and recreating the
editor. Geometry references: source/ui/PluginEditor.{h,cpp} and
source/ui/GlobalEditor.cpp in the pinned release. No parameter setter,
synthetic image, or fallback UI is used. This is separate from Dexed DSP
testing and does not, by itself, prove this editor on Android.


On ARM use [android dexed] [dexed window] [android gui] for
the JUCE window alone, not audio. This profile contains editor.exe and
the separately verified Dexed bundle but no SDK sample or stream.exe.
Use a 1024x768 private X display so the actual 866x674 editor is never
clipped. A regular 480x800 AVD shows it at aspect-preserving scale.
Win32 captures have absolute, host-selected destinations because this
instrument changes the process working directory when loading its theme.


On some virtual displays the JUCE software renderer paints the first
frame and receives the real edit, but an absent vertical blank leaves
its deferred invalidations queued. See GDIRenderContext in [the pinned
JUCE source](https://github.com/juce-framework/JUCE/blob/dabd5ad13cd869cba41046947fffc8e5ce5cd662/modules/juce_gui_basics/native/juce_Windowing_windows.cpp#L4676-L4716).
If the actual changed switch is missing after the gesture, the worker
asks Windows to repaint the child HWNDs once. No substitute drawing,
parameter setter or second click is allowed. DEXED_WM_PAINT logs this case.

### Checking DSP recovery after the runner is gone

Run python3 -B experiments/live/dexed_evidence.py path/to/live-evidence
and add --recovery for the fault-injection lane. The report checks
the official PE hash, app/launcher/Box64 identities and capabilities,
MIDI requests on both sides, actual frames played and independent
Android virtual sound-card output. Recovery additionally requires
one app and three different Box64 PIDs, in order: rejected module,
stalled command channel, real playback. Equality to the Windows source
PCM is reported, not required. The watchdog tests also use isolated
helper processes for no header, a partial packet, lifecycle cancellation
and a process that ignores a closed pipe.

The first AOSP Dexed run matched Windows PCM but did **not** pass the
independent output check: the device peak was 104/32767 and only four of
the required six windows per note qualified. For this single quiet patch,
the Android lab now applies a fixed 4× (+12.04 dB) track trim after hashing
the raw worker reply and before AudioTrack, with a second hash checked
against the independently scaled Windows result. Reject, rather than clip,
out-of-range samples. No system volume changes or detector relaxations.
The device recording now preserves the measured tail through the nearest
quiet run, rather than clipping half a second after the last pitch match.
For a continuous excerpt, saved_window_range gives the exact 2,048-frame
source interval (start inclusive, end exclusive). This is only cropping:
no synthesized samples, normalization or edits to the recorded stream.

The Dexed lab requests a four-batch AudioTrack buffer to absorb startup
jitter. This is a functional test, not a low-latency target. If a short
failed device capture is retained, it is labelled unverified-device.wav.


### Private source build

On a clean Windows x64 desktop with MSVC, CMake 3.25+, Python 3.11+ and
Git, build the exact SDK source revision privately. Use short paths and
a new output directory **outside** the source trees. The two editor
controls move the cursor in this disposable Windows desktop.

    git clone --no-checkout https://github.com/steinbergmedia/vst3sdk.git C:\vst
    git -C C:\vst checkout --detach 3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96
    git -C C:\vst submodule update --init --depth 1 --jobs 4 base cmake pluginterfaces public.sdk vstgui4
    python -B experiments/live/sample_bundle.py build C:\vst C:\aya-private

The command refuses changed sources or unpinned submodules. It builds
the real plug-in, both hosts, the standalone DSP reference, and the
same-instance control/edit comparison. Inspect evidence/rebuild.json.
A rebuild need not have the same PE timestamp/hash as the original.
The [editor only] [rebuild sample] control uploads **only JSON results**.

For private replay, transfer workers/ and windows.zip from this build into
a fresh copy of the same Ayaori commit on a disposable Linux ARM64 runner.
Do not publish the package. Obtain the windows.zip SHA-256 independently
from the Windows build log, not by accepting an unverified download.
Set AYAORI_PRIVATE_SAMPLE_SHA256 to that digest for stage.sh only. The
private override is rejected inside GitHub Actions, where the original
fixed digest remains mandatory. Use a fresh directory for every run.

The Java shell needs JDK 17+, Android platform 35 and build-tools 35.0.0
on an x86_64 Linux SDK machine. Run the first command there and copy
unsigned.apk into the ARM64 checkout. The VM-only steps assume the same
Ubuntu 24.04 ARM runner dependencies as vst3-enforcing.yml. They install
build tools on that disposable host, **not** on a phone. Choose the
integrated selector for sound plus editor, or GUI_ONLY=true alone for
the window without audio.

    bash experiments/enforcing/build-shell.sh unsigned.apk

    export RUNNER_TEMP="$(mktemp -d)"
    source experiments/x11/arm-tools.sh
    AYAORI_X11_STAGE="$PWD/stage" AYAORI_VULKAN=1 bash experiments/x11/build-native.sh
    export INTEGRATED=true
    AYAORI_PRIVATE_SAMPLE_SHA256="<trusted Windows digest>" bash experiments/enforcing/stage.sh
    bash experiments/enforcing/boot.sh

Keep signed runtimes and third-party executables private. The entry
point is a fixed QA activity in a clean virtual device, not a Play Store
package, an arbitrary plug-in browser, or a hardware performance claim.


### Same-component Dexed control

Use the independent [android dexed] [dexed window] [android live] profile
(no [android gui] or [android recovery]). Dexed uses a GDI path, not the
sample's Direct2D path. Windows and Wine compare a no-edit control with
the real JUCE **Mono Mode** switch. To run these controls without an AVD:

    python experiments/live/integrated.py <path>/editor.exe <path>/Dexed.vst3 --dexed --mode control
    python experiments/live/integrated.py <path>/editor.exe <path>/Dexed.vst3 --dexed --mode edit

The host obtains the switch's ID from the controller. In this profile both
N commands play the **same C4+G4 dyad**; no note expression is sent.
The no-edit control must retain both voices. A real switch must leave only
C4 on the second attack (the lower pitch wins in this version of Dexed).
The Android lab applies a fixed 3× output trim, not 4×: the chord has
greater peak amplitude. Both reject clipping. The QEMU monitor requires
two simultaneous, frequency-matched fundamentals with comparable power,
then C4 alone, separated by quiet windows. A desktop control is not
evidence of Android playback or touch.

### Repeat the Dexed lane after CI artifacts expire

Use the same Ayaori commit on all three disposable hosts. No old
Windows plug-in archive is required. In a clean Windows x64 PowerShell
with Visual Studio, Python 3.11+ and CMake 3.25+, create only the hosts
and reference measurements:

```powershell
git clone --no-checkout https://github.com/steinbergmedia/vst3sdk.git upstream
git -C upstream checkout --detach 3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96
git -C upstream submodule update --init --depth 1 --jobs 4 base cmake pluginterfaces public.sdk
cmake -S experiments/live -B build -A x64 "-DVST3_SDK=$((Resolve-Path upstream).Path)"
cmake --build build --config Release --target stream editor state_buffer_test --parallel 4
./build/Release/state_buffer_test.exe
mkdir workers
Copy-Item build/Release/stream.exe,build/Release/editor.exe workers/
python -B experiments/live/dexed.py fetch instrument
python -B experiments/live/dexed.py run workers/stream.exe instrument/Dexed.vst3 --out workers/dexed.json
```

Check the output and successful exit at every step. Build the first-party
unsigned shell on the Linux x86_64 SDK host as above. Copy only
`workers/` and `unsigned.apk` into a fresh matching checkout on the Linux
ARM64 test runner. Use the same build tools, JDK and dependencies as
[the workflow](../../.github/workflows/vst3-enforcing.yml), not an existing
Android phone. With a fresh signed profile per run:

```sh
set -euo pipefail
export RUNNER_TEMP="$(mktemp -d)"
# The [stock 34] comparison uses API 34 r04 / 3 vCPUs / 3072 MiB.
# Omit STOCK_API for the original API 33 r02 / 2 vCPUs / 2048 MiB.
export STOCK_API=34
export DEXED=true DEXED_WINDOW=true INTEGRATED=true GUI_ONLY=false RECOVERY=false
source experiments/x11/arm-tools.sh
AYAORI_X11_STAGE="$PWD/stage" AYAORI_VULKAN=0 bash experiments/x11/build-native.sh
bash experiments/enforcing/stage.sh
bash experiments/enforcing/boot.sh
```

For the separate DSP-recovery lane instead, use `DEXED=true RECOVERY=true`
with `DEXED_WINDOW=false INTEGRATED=false GUI_ONLY=false` and omit the two
X11 preparation commands. Staging fetches and verifies the exact Windows
module even for this lane. Inspect `evidence/` with the checks in
[RESULTS.md](RESULTS.md). A signed profile match is not a GUI pass.
