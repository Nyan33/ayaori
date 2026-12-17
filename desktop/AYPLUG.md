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
4. The exact official release opens directly. Studio checks the full
   platform-specific package against its compiled catalog, even if you
   unpacked it yourself. A mismatched or unrecognized build stays
   unloaded. For a build you installed deliberately from a publisher you
   trust, select it, then use **Project → AYPLUG → Review local plug-in…**
   to inspect and approve that exact installation. Native code runs
   **inside Studio, not in a sandbox**. A hash printed by the package is
   not proof of its publisher. The optional editor and permanent local
   approval are separate choices in this manually opened panel.
   A changed version, binary, editor, artwork or installation path is
   not covered by a custom approval. Projects never carry approval.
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

## Open a bank or a preset

These commands require the Studio host with SDK 2.2 editor services and
the `nativeMedia` project extension. An older Studio ZIP does not gain
support from installing the SDK. There is no separate runtime host to
launch: keep the Qt libraries supplied with the desktop build beside
Studio, and use an editor built for the same OS, CPU and Qt/compiler ABI.
For example, do not mix MSVC and MinGW Qt editors on Windows. Do not copy
another Qt installation into a plug-in folder.

**Project → AYPLUG** applies to the selected track. A plug-in with no
custom editor also has a parameter window with its own bank and preset
buttons. An approved custom editor opens as a separate window inside
Studio. Closing it does not remove the instrument from its track.

| Instrument | Starting with an empty track |
| --- | --- |
| Ivory Cart | Open the cartridge and choose a local `.sf2` file. Audition a program without changing the song, then select it. Silent until a bank is loaded. |
| NoRef | Choose a compiled `.nrb` playback bank. In a compatible editor, **Edit** makes a draft and **Apply** replaces the bank as one undoable change. After host Undo/Redo, refresh a stale draft before applying again. The recording project is not a playback bank. |
| Kinu | Use **Open Kinu patch…** for a `.kinu` bank or **Factory…** for a supplied `.aypreset`. A new bank supplies its own controls. This is separate from the Kinu editor in legacy projects. |
| Ginny and Nessie | Compatible ABI 2 editions can exchange patch and lane changes with their editors. Old ABI 1 editions still use the [chip host](../native/README.md). |
| Noire 六 | The existing approved ABI 2 editor and model still work without a media bank. |

**Load factory preset…** uses the installed package's `Presets/` folder. Kinu
shows a searchable sound list: pick a category, step through with **Previous**
and **Next**, and use **Audition** for a short note. Browsing and auditioning
do not change the track. Only **Load** or a double-click applies a sound;
**Cancel** keeps the original. The editor shows the matching factory patch name
after reopening a project; an unrecognized bank is labeled **Custom patch**.
No preset is inserted by scanning or listed as a separate instrument.
**Save new preset…** writes a new `.aypreset` beside the package, not
inside it. Choose a writable local data drive; a rejected destination
does not silently fall back to the system profile. **Load preset…** checks
the instrument ID, format and state schema, size and digest. The current
format is **AYP3, format 1 / state schema 1**. It contains the processor's
opaque state and, when needed, the bank type and SHA-256, never a path,
executable or approval. Migrate old standalone preset formats offline;
this does not change the existing project state reader.

```text
Example.ayplug/Presets/<factory-name>.aypreset
Example.ayplug/media/<sha256>.bin
Example.ayplug.data/<id>/Presets/<user-name>.aypreset
Example.ayplug.data/<id>/media/<sha256>.bin
```

By default **Save new preset…** does not copy audio. For Kinu and NoRef,
check **Save with audio** to store a validated playback bank next to
`Presets/`. Move the user preset and its matching `media/` file together.
The host checks the exact user copy, then the approved factory bank only
if the user copy is absent, never if it is corrupt or linked. A standalone
preset outside these trees requires the matching bank already loaded.
Select a required SoundFont separately; presets never bundle SF2s or
NoRef's raw takes. Only redistribute material you have permission to share.

## Project recovery

Saving a project copies available banks to
`Song.ayaori.media/media/<sha256>.bin`. Keep that folder with the song.
A project never needs the original preset file. Same-content banks share
one stored object. A detached project or changed bank is marked missing;
choose **Relink original …** to restore the *same* bytes. **Open …**
instead chooses a new bank; its changes can be undone. If a bank is
missing, saving preserves its fingerprint but cannot reconstruct the
bytes. Export only after restoring the missing instrument and bank.

On another computer, or with an unapproved, moved or changed installation,
the track may read **Missing**. It is silent, not replaced by a built-in
synth. Editing or saving does not discard the notes or instrument state.
Keep the original project until you have verified compatibility. Install
the matching package and choose **Relink instrument…**. If several
copies exist choose the exact `.ayplug` directory. If Studio cannot verify
the original release, it gives a status message and leaves the project
unchanged. A manually selected build can use **Review local plug-in…**. Only a compatible instance
can accept the saved state. **Forget approval** removes permission for this
build, including other instances using the same identity. Explicitly
relink an intact official installation or review a custom one before reuse. An audio export requiring an unlinked instrument fails
rather than silently dropping it. MIDI export does not require the binary.

## Scope of this preview

- The desktop host supports **ABI 2 MIDI instruments** with stereo output,
  bounded opaque state and optional media banks. This instrument path
  does not load ABI 1 devices or install effects as instruments. VST3
  has a different [worker and limits](../experiments/vst3-host/README.md).
  VST3 print inserts cannot share this track.
- A compatible optional `ayeditor` v1 companion uses the host's Qt 6
  Widgets runtime. Processor telemetry and 3D assets are optional. A
  Qt-only companion has neither asset field; a GLB requires both its path
  and digest. Without a companion, use the generic parameter
  window. Editor gestures commit at the end of an edit.
- Tap a Piano Roll key for a short preview. **Ctrl+K** arms the selected
  instrument for live playing: **A W S E D F T G Y H U J K** play a
  chromatic octave, **Z / X** shift octaves and **Esc** disarms it.
  Held notes and chords use the instrument's own polyphony. This does
  not record notes, modify clips or include the preview in exports.
  New profiles request 256 frames at 48 kHz. Existing profiles keep their
  saved buffer; change it under **Audio**. The requested duration is not
  a measurement of output latency.
- Per-note pitch slides require `AY_GLIDE_V2`. Their duration is converted
  to sample frames using the song clock. These slides are not a full MPE
  controller implementation. The instrument determines its sounding range,
  command semantics and bend limits.
- Bank files are capped at 384 MiB each (256 MiB for Ivory Cart).
  Studio retains up to 512 MiB of bank data including Undo revisions;
  each content store allows 1 GiB. If necessary, save and reopen the
  project to clear unused in-memory revisions, or choose another data
  drive. The host never removes existing user content to meet a limit.
- A source render allows up to 1,048,576 scheduled events, the SDK's
  per-block event cap, and 65,536 non-silent blocks of 256 stereo float
  frames (128 MiB of sample payload per track). Silence consumes no stored
  sample blocks. Very long sustained material can hit this bound, even for
  a short selected range. Render shorter source arrangements in that case.
  Forward rendering can take time after edits. Scheduled notes read
  the resulting print. Live audition uses a separate, prepared processor
  on the audio thread instead of waiting for that render.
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

## Optional local regression fixtures

Build Studio with `AYAORI_DESKTOP=ON`. The tests do **not** download any
plug-in or use production preferences. Pass absolute paths to trusted
local test packages and synthetic inputs as CMake cache variables:

- `AYAORI_TEST_IVORY_PACKAGE`: the Ivory Cart 1.0 package with its editor.
- `AYAORI_TEST_KINU_PACKAGE` and `AYAORI_TEST_KINU_BANK`, or
  `AYAORI_TEST_NOREF_PACKAGE` and `AYAORI_TEST_NOREF_BANK`: a processor and
  a bank with a sounding MIDI 60.
- `AYAORI_TEST_KINU_FACTORY_PACKAGE`: Kinu's real 108-sound factory package
  or the eight-preset legacy fixture, with matching digest-named media.
- `AYAORI_TEST_NOREF_EDITOR_PACKAGE` and `AYAORI_TEST_NOREF_DECK_A` /
  `AYAORI_TEST_NOREF_DECK_B`: reference NoRef editor and synthetic NRB1
  decks with at least two mapped slices (first notes 48 and 36).

Run `ctest --test-dir build -R 'ay_media_bank|desktop_ay' --output-on-failure`.
Configure again if any fixture changes. Captures come from the actual
Studio process running Qt offscreen. These tests are not a physical audio
device, GPU or clean Windows desktop sign-off.
