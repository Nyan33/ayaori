# Ayaori · Roadmap

All cross-platform milestones are open. Checked items record specific prototype tests, not product readiness. The native workstation and the optional Windows plug-in experiment can progress independently. Each milestone ends with a reproducible demonstration, not a feature count.

## Android build and test boundaries

- [x] [Cross-compile the engine](docs/ANDROID.md) for ARM64, API 26; build
  the first-party diagnostic shell against API 35. Neither is the editor.
- [x] [Separate Live Keys lab](experiments/android-keys/RESULTS.md): confirm
  one Windows instrument produces PCM and the playback head advances on
  one physical Android 14 ARM64 device. No acoustic latency measurement.
- [ ] Integrate a native Android editor, exercise lifecycle changes and
  verify the project round trip independently of the compatibility lab.

## Studio evidence

Run the [Studio test commands](README.md#build-the-studio). The optional Qt
test drives the same executable as a musician. `--smoke DIR` writes actual
workspace, browser, automation, piano, mixer, compact and touch captures,
a project and a Type 1 MIDI file. It uses Qt input events and a memory audio
sink, not physical speakers or a touchscreen.

- [x] Reopen the edited project and an embedded sample without its source WAV.
- [x] On Linux / Qt 6.8.2, move a named project between two test profiles.
  Check a shared recording and sampler, SF2, pattern links, an independent
  duplicate and a retained automation clip. Cancel and reject incorrect WAV
  and SF2 replacements, locate renamed originals, Undo/Redo, save, reopen
  and compare one second of stereo PCM (`--smoke-project-transfer DIR`).
  This tests rendering in memory, not a hardware audio route.
- [x] In the same Qt build, test the folder sheet, remembered parent,
  changed-only snapshots and managed-copy recovery
  (`--smoke-project-storage DIR`). Drive Project browser selection,
  detach/delete and linked patterns in the front end
  (`--smoke-project-browser DIR`). On Linux with the minimal platform,
  include the platform drag loop; offscreen uses the placement menu.
- [x] On Linux x86-64, use the optional project-local bank check with
  separately installed Kinu 1.0, NoRef 1.1 and Ivory Cart 1.0. Compare PCM
  after a folder transfer and explicit local approval, at 44.1 and 48 kHz.
  No plug-in binaries or third-party banks are part of the test suite.
- [x] In one audio lane, load two overlapping recordings and a fully enclosed
  insert. Shape manual and automatic fades on the waveform, Undo, save, remove
  the two external sources and reopen. Compare 336,000 live stereo frames with
  File → Export (`--smoke-audio-clip DIR`). The engine also checks 256 placements
  through bar 1,901 and coexistence with embedded AyPlug banks and external FX.
- [x] Load a [separately approved ABI 2 instrument](desktop/AYPLUG.md),
  restore a saved track in another Linux process, and retain notes after
  removal or replacement of its binary (`desktop_ayplug`).
- [ ] Verify desktop native instrument and companion editor interaction
  on a physical Windows machine.
- [x] Check a two-bar source repeated for five bars, mixed signatures, Undo and
  the final partial repeat in the rendered audio.
- [x] Exercise transport, editor navigation, file preview and browser shortcuts.
- [x] Verify touch press, second-contact cancellation, pinch, release without
  a stray note, and one-finger creation via synthetic Qt touch events.
- [x] Render aligned stems and MIDI with the same range and tempo clock.
- [x] Test fragmented PCM16 and float playback reads against a reference render.
- [x] Set separate folders, scan without loading plug-ins, use the same
  catalog in the browser, Add Instrument and Add FX. Exercise invalid
  files, simultaneous reads into different tracks and project changes.
- [x] Play two edited Kinu instances, slides and automation. Reopen the
  project; compare 768,000 stereo PCM16 frames from the live byte stream
  and File → Export with `--smoke-library DIR`. No physical audio device.
- [x] Drop two WAVs onto Kinu, edit loop and modulation, reorder effects
  inside the patch, delete the source WAVs, then reopen the project and
  recall the patch on another channel without changing its mixer effects.
  `--smoke-kinu DIR` compares Play and File → Export for the hybrid song.
- [x] On Linux, save and reopen a portable Kinu patch, reject a simulated
  C: destination and recover via an explicit local choice. Check collision,
  partial-write and read-only handling and move two independent instrument
  folders. See [portable tests](portable/README.md). Native Windows pending.
- [x] Add ten independent delays in F9; edit two, bypass one, set another to
  30% Mix, change their order, undo/redo and reopen. Check both device-only
  and mixed projects, full and compact layouts and playback versus PCM16 export
  with `--smoke-fx DIR`.
- [x] Drive a named, pinned Pre-Master through F9, connect parallel
  and exclusive sends, reject feedback and compare live playback with
  PCM16 export after reopening. Check legacy source pads, independent FX
  windows and 820 × 512 touch layout with `--smoke-mixer DIR`.
- [x] Confirm wet track stems bypass the Master chain and a partial bounce
  matches the same slice of the full render at 44.1, 48 and 96 kHz.
- [x] In the opt-in Linux Qt build, drive an external Dexed 1.1.1 from
  typing keys and synthetic touch, including chords and release. Verify
  simultaneous cached playback, reloading Mono after a parameter edit,
  and that monitoring does not change the MIDI or exported cached audio.
- [x] With a test child, exercise a late block, invalid replies, process
  exit, a hung process, queue overflow, restart, and fragmented PCM16 and
  float32 output. Count allocations and frees during audio pulls.
- [ ] Repeat gestures on real hardware and check the negotiated audio route.
- [ ] Measure live end-to-end latency and sustained underruns on Windows
  and Linux audio devices. Do not infer either from a memory-sink run.

## M0 · Hear the same bar everywhere

- [x] Build a headless C++20 engine and a simple built-in instrument. Schedule a bar with a retrigger, a rest and a note crossing a block boundary.
- [x] Render at 44.1 and 48 kHz with 64, 128, 256 and irregular block sizes. Compare event sample positions and output length across partitions at each rate. Check for finite, non-silent audio and no stuck voices after stop or seek.
- [ ] Smoke-test Windows first, then Linux and a physical Android device. Record the negotiated format and route. On Android, interrupt playback and reconnect headphones without crashing or leaving a sustained note.

**Pass:** the same session plays on all three platforms and renders offline with no device, UI or external instrument.

## M1 · Finish an eight-bar idea

- [x] At 120 BPM in 4/4, create Drums, Bass and Lead. Draw Bass A in bars 1–4, duplicate it into bars 5–8, and change the ending. The first four bars must stay untouched.
- [x] Desktop headless regression: address a linked pass, edit four notes in seven presses with one pencil, then save and reopen the second of two Lead tracks with a gain ramp and Delay. Compare two playback wraps to the two-bar WAV at 44.1 and 48 kHz (`desktop_phrase`). This checks rendered samples, not a physical audio output.
- [ ] Write the lead over read-only bass ghosts. Audition, snap, resize and edit velocity. Undo a full drag in one step and redo it. Repeat with touch, including a two-finger zoom that creates no stray note.
- [ ] Save on Android, reopen on Linux and Windows, then export stereo WAV. Check note IDs, timing, velocity and levels. With tails disabled, eight bars must be exactly 16 seconds (768,000 frames at 48 kHz).
- [x] Simulate a failed save and verify that the previous project still opens. Confirm a malformed file cannot replace the active session.

**Pass:** complete the workflow offline with built-in sounds, without hand-editing files. Compare repeated renders of the same fixture on the same build.

## M2 · Arrange and perform

- [x] Import WAV into an empty track, double-click to trim/replace,
  audition, fit timing and create a shared sampler; verify Piano Roll,
  Undo, save and reopening with the WAV removed. Exercise keyboard
  reachability at 100–200% (`desktop_audio_clip`, Linux Qt offscreen).
- [x] Check absolute clip timing and offline/export sample agreement:
  separate pitch and time, shifted vocal formants, drum onsets, and
  cross-rate reads and tempo ramps (`audio_clip`, `desktop_audio`).
- [ ] Listen and check clip editing, output, and preview on native
  Windows and physical Android hardware.

- [ ] Add a clip launcher beside the Arrangement. Launch at the next bar, let only one source drive each track, and provide an explicit return to Arrangement.
- [ ] Capture a performance into independent arrangement placements. Undo the whole take in one operation without altering the source clips.
- [ ] Add track level, pan, mute, solo and meters. Verify that live routing matches export for the captured arrangement.
- [ ] Play the built-in eight-bar fixture on repeat while editing for five minutes. Target zero underruns at 48 kHz / 256 frames on a named reference device. Record device, OS, route, actual buffer, callback timings and underruns. Try 128 frames separately. A 256-frame block lasts 5.33 ms, not the total output latency.

**Pass:** capture a take, reopen it and hear the same arrangement without launching anything manually.

## P0 · Separate compatibility experiment

1. **Windows control:** build Steinberg's Note Expression Synth from source. Use a minimal x64 VST3 host to send note events, render WAV, open and close the editor, change a parameter and restore state in a fresh instance. Record the versions and fixture hash.
2. **Linux control:** repeat with a native Linux build. Keep failures distinct from Windows compatibility issues.
3. **Android offline:** run the same Windows x64 host and plug-in through Wine + Box64 on ARM64. Compare onset, duration, level and state recall against the Windows control. Record failures by stage. If offline rendering fails, stop before live integration.
4. **Android live:** measure underruns, added latency and thermal behavior. Kill the worker during playback; the remaining tracks must continue and the project must still save. Test editor input separately.
5. **Expand only after evidence:** repeat with Surge XT, then consider a user-supplied licensed Serum installation. Do not redistribute plug-in binaries. Report compatibility per build and device, never for the whole format.

If the bridge is not reliable, keep it out of the default app. Evaluate Linux CLAP and Android AAP independently. VST2 is outside the initial scope.
