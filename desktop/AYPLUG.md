# A downloaded instrument in Studio

1. Choose a package for this OS and CPU. Extract its ZIP **in full** to a
   writable location on a data drive. Keep `Example.ayplug/` intact,
   including its manifest and any companion or resources. A bare DLL, the
   outer ZIP and a data folder are not instruments.
2. In **Options → Plug-in folders…** choose **Add folder…**, select the
   parent of `Example.ayplug/`, then **Apply and rescan**. Studio reads
   metadata without starting a processor or editor. Scanning is not a
   security review. **Unavailable** explains unsupported entries.
3. Choose **Add → Add Plug-in…**, **+** above the track headers or
   **Ctrl+Shift+T**. Search for the instrument by name and choose
   **Add instrument track**. Check the
   actual path, ID and processor SHA-256 against a release you independently
   trust. An optional Qt editor and model have their own digests and an
   unchecked permission. Decline the editor to use Studio's generic controls.
4. Choose **Trust and load** only for a trusted build. Native code runs
   **inside Studio, not in a sandbox**. The digest identifies a build; it
   does not verify its author. Remembering the exact installation for this
   computer is also opt-in. The project never carries execution permission.
5. Double-click the track header to show the instrument again. Use its
   pattern or **F7** to draw notes. The instrument may reserve ordinary
   low MIDI keys for silent commands. In Ayaori C0 is MIDI 12. There is no
   separate technique lane. Commands arrive after note-offs and before
   attacks at the same sample, then slides. Scale snap does not retune a
   reserved key. A command is not a slide source or target.
6. Press **Play**. After a source edit Studio prepares instrument audio in
   a worker. Playback and looping read the original performance at the
   chosen position, including prior commands and any note already sounding.
   Insert ordinary Studio effects on that mixer channel. Export renders
   the source again at the selected sample rate.

## Settings and recovery

**Project → AYPLUG** applies to the selected track. **Save new preset…**
writes a fresh `.aypreset` to `Example.ayplug.data/<id>/Presets/` next
to the installed package, never inside its signed content. It does not
replace an existing preset or silently move files to the system drive.
Use **Load preset…** for a compatible instrument with the same ID. A preset
contains a checked opaque instrument state, not an installer or a permission.
Project saves capture those settings without depending on the preset file.

On another computer, or with an unapproved, moved or changed installation,
the track may read **Missing**. It is silent, not replaced by a built-in
synth. Editing or saving does not discard the notes or instrument state.
Keep the original project until you have verified compatibility. Install
the matching package and choose **Relink / review trust…**. If several
copies exist choose the exact `.ayplug` directory. Review any change in
binary hash, including moving between OS builds. Only a compatible instance
can accept the saved state. **Forget approval** removes permission for this
build, including other instances using the same identity. Review the build
again before reuse. An audio export requiring an unlinked instrument fails
rather than silently dropping it. MIDI export does not require the binary.

## Scope of this preview

- The desktop host supports **ABI 2 MIDI instruments** with stereo output,
  bounded opaque state and no external media-bank dependency. Effects,
  media banks and ABI 1 devices are not loaded through this path. VST3
  has a different [worker and limits](../experiments/vst3-host/README.md).
  VST3 print inserts cannot share this track.
- A compatible optional `ayeditor` v1 companion uses the host's Qt 6
  Widgets runtime and consumes opaque processor telemetry; it is not a
  universal editor ABI. Without a companion, use the generic parameter
  window. Editor gestures commit at the end of an edit. Audition is a
  short, single-note preview, not a live input driver.
- Per-note pitch slides require `AY_GLIDE_V2`. Their duration is converted
  to sample frames using the song clock. These slides are not a full MPE
  controller implementation. The instrument determines its sounding range,
  command semantics and bend limits.
- A source render allows up to 1,048,576 scheduled events, the SDK's
  per-block event cap, and 65,536 non-silent blocks of 256 stereo float
  frames (128 MiB of sample payload per track). Silence consumes no stored
  sample blocks. Very long sustained material can hit this bound, even for
  a short selected range. Render shorter source arrangements in that case.
  Forward rendering can take time after edits. Reading playback never
  calls a plug-in from the audio callback.
- A clean Studio build has no downloaded instrument, editor or model.
  The `desktop_ayplug` CTest uses its own small test module, not a user
  plug-in. It checks a temporary installation, explicit approval, project
  reopen in a separate process, missing and changed modules, and WAV export.

The [Windows packaging workflow](../.github/workflows/studio-smoke.yml)
also exercises the staged EXE with [Noire Six 1.0.0](https://github.com/Nyan33/ayaori-noire-roku/releases/tag/v1.0.0).
It verifies the ZIP, processor, editor, artwork and both manifests before
running `--smoke-ayplug` with explicit processor and editor pins. A disposable
profile tests two tracks, editor controls, preview, slides, project recall,
refusing changed modules and WAVs at 44.1 and 48 kHz. The fixture and its
captures stay in the runner’s temporary directory, outside the Studio ZIP.
The test does not grant permission to any installation on your machine.
