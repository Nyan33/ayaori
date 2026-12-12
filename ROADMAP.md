# Ayaori · Roadmap

All milestones are open. Checked items refer only to the engine or explicitly named experiments. The native workstation and the optional Windows plug-in experiment can progress independently. Each milestone ends with a reproducible demonstration, not a feature count.

## M0 · Hear the same bar everywhere

- [x] Build a headless C++20 engine and a simple built-in instrument. Schedule a bar with a retrigger, a rest and a note crossing a block boundary.
- [x] Render at 44.1 and 48 kHz with 64, 128, 256 and irregular block sizes. Compare event sample positions and output length across partitions at each rate. Check for finite, non-silent audio and no stuck voices after stop or seek.
- [ ] Smoke-test Windows first, then Linux and a physical Android device. Record the negotiated format and route. On Android, interrupt playback and reconnect headphones without crashing or leaving a sustained note.

**Pass:** the same session plays on all three platforms and renders offline with no device, UI or external instrument.

## M1 · Finish an eight-bar idea

- [ ] At 120 BPM in 4/4, create Drums, Bass and Lead. Draw Bass A in bars 1–4, duplicate it into bars 5–8, and change the ending. The first four bars must stay untouched.
- [ ] Write the lead over read-only bass ghosts. Audition, snap, resize and edit velocity. Undo a full drag in one step and redo it. Repeat with touch, including a two-finger zoom that creates no stray note.
- [ ] Save on Android, reopen on Linux and Windows, then export stereo WAV. Check note IDs, timing, velocity and levels. With tails disabled, eight bars must be exactly 16 seconds (768,000 frames at 48 kHz).
- [ ] Simulate a failed save and verify that the previous project still opens. Confirm a malformed file cannot replace the active session.

**Pass:** complete the workflow offline with built-in sounds, without hand-editing files. Compare repeated renders of the same fixture on the same build.

## M2 · Arrange and perform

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

## Built-in devices experiment

These checks apply to the standalone rack and headless engine, not the
unified workstation or physical devices.

- [x] Load two original SF2 patches, drive them at 44.1/48 kHz, and reject
  truncated banks or missing/changed companion assets.
- [x] Check EQ response, musical-time delay, room decay, stereo dynamics,
  sample-peak control and real gain-reduction readings against rendered audio.
- [x] Compare split and contiguous rendering, preserve compatible insert
  tails on stream replacement, and instrument C++ allocations and frees.
- [x] Slide one held note across pitch, fine tuning, pan and level without
  moving its neighbour. Verify state recall and mid-slide seek.
- [x] Exercise the real rack controls offscreen and compare the playback
  source against the exported WAV, not just against a second screenshot.
- [x] On a blank Bass insert list, add ten independent delays through
  the Qt menu, edit two, bypass one, drag another to 30%, reorder, undo,
  redo, save and reopen. Compare every playback sample with the WAV and
  verify the result differs from the bypassed reference.
- [x] Keep two v4 fixtures playable after migration to v6, exercise every
  built-in FX on a track and on Master, and reject oversized or unknown FX.
- [ ] Integrate with the desktop mixer, migrate both experiment formats and
  verify Android and Windows hardware, device changes, and underrun counts.
