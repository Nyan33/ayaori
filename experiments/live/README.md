# Instrument editor and live pull probe

This branch is separate from the [offline reference](https://github.com/Nyan33/ayaori/actions/runs/48986401703).
Use the push workflow on experiment/vst3-live before the seven-day pinned
Windows artifact expires. No runtime, SDK, plug-in or combined APK is committed.
See ../enforcing/GAMENATIVE.md for provenance. That document's offline WAV
checks apply only to the baseline branch.

* Windows builds two new C++17 hosts against the pinned MIT Steinberg SDK.
  Both use the **same previously built VST3**, not a substitute instrument.
  The window job creates an HWND, attaches the actual editor, captures its
  screen pixels, clicks Bypass Note Expression with SendInput and checks
  both VST3 callbacks and the changed checkbox pixels. The separate stream
  worker control is paced, but has **no Windows device**.
* Android 13 ARM64 target 35 uses the same stream.exe, Wine and Box64,
  with no extra permissions. On demand, new note events control VST3
  kRealtime processing in 256-frame blocks. Each host pull returns just
  4096 stereo PCM16 frames over a pipe. The APK sends C4, release, G4,
  release as playback progresses and reports the pre-device hash,
  AudioTrack playback head, route and underruns. There is no WAV input,
  PCM export or bundled expected audio. The emulator's host PulseAudio
  monitor independently records the output; the job requires both pitches
  in order separated by quiet windows. Its recording is **not** the host's
  reference stream. Interruptions under software emulation are possible.
* An independent Android GUI probe also launches editor.exe and records
  diagnostics. This baseline does not provide an X server. Look for an
  explicit ANDROID_WINDOW_OK; neither a green sound job nor a Windows
  screenshot establishes that the editor is visible on Android.

No claims about phone latency, stable real-time performance, arbitrary
plug-ins, production packaging or simultaneous editing and playback.
