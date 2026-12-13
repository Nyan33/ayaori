# Ayaori Studio

The cross-platform workspace and Win32 reference host in this branch share
a C++20 audio engine, offline renderer, Undo history and project format.
Use **AyaoriStudio** for the file browser, expanded editors, meter markers,
the shared device catalog, Kinu, short WAVs, SoundFonts and serial effects. **Ayaori.exe** is the smaller Win32
reference, not the new interface.

### Build the Studio

Install Qt 6.5+ Widgets, Concurrent, Multimedia and Test, select that SDK in
`CMAKE_PREFIX_PATH` or use Qt's `qt-cmake`, then run:

```sh
cmake -S . -B studio -DAYAORI_DESKTOP=ON -DCMAKE_BUILD_TYPE=Release
cmake --build studio --config Release --parallel
ctest --test-dir studio -C Release --output-on-failure
```

On Linux launch `studio/desktop/AyaoriStudio`; for a multi-config Windows
build use `studio/desktop/Release/AyaoriStudio.exe` with that Qt SDK on PATH
or deploy the runtime with `windeployqt`. Neither requires Blender at runtime.

- **Ctrl+B**: show or hide the browser. Search in the current folder, star
  locations, preview a WAV, drop it on a track or use the plus button.
  A project embeds short samples. See [format and limits](desktop/FORMAT.md).
- In **Edit → Preferences → Library**, add plug-in and sample folders. In
  **Plug-ins**, search for Kinu and press Enter. The same browser is in
  **F9 → Instrument → + Instrument** and **Add FX**. Dim external entries
  are inventory only; scanning never loads native code.
- **Optional VST3 build:** [configure the external worker](experiments/vst3-host/README.md)
  and select a trusted local instrument via **Project → Attach / relink VST3
  instrument**. Press **Ctrl+K** or the small keyboard beside Ghost in the
  piano roll. Play **A W S E D F T G Y H U J K** (C4 to C5), **Z/X** for
  octaves, or drag on the piano keys. **Esc** disarms, **Stop** disarms and
  rewinds. This is a dry monitor, not recording. It leaves clip playback
  and WAV export on their cached instrument and insert paths.
- [Kinu](desktop/LIBRARY.md) has two independent wavetable/sample
  oscillators. Drop a WAV onto A or B. **Matrix** routes macros, key,
  velocity, an envelope or LFO. **FX** adds inserts inside the patch,
  separate from F9. Try `Examples/Kinu-Hybrid.ayaori` and the portable
  `Examples/Nacre.kinu` in the test ZIP. Classic table-only projects
  still write schema 7; hybrid settings or macro lanes require 8.
  Save copies when using older versions.
- Double-click a pattern or use **F7** for the piano roll. Choose **B** draw,
  **V** pointer or **E** erase; drag velocity handles, Ctrl-drag copies.
  Set the source endpoint on the roll ruler, then drag a placement's right
  edge to repeat rather than stretch. **Ctrl+D** makes an independent copy.
- **Project settings** changes the initial meter. Right-click the arrangement
  ruler for a marker. **F8** opens automation, double-click for detailed
  point values. **Ctrl+,** opens preferences.
- **Edit → Preferences → Editing → Touch layout** keeps one editor in view,
  gives toolbar icons and file rows 44 logical pixels, and folds the menus
  into **⋯** on a narrow screen. Double-tap a clip to edit; swipe the piano
  keys to scroll or pinch in the grid to change the pitch range. A second
  finger cancels the draft note. This is a desktop tablet layout, not an APK.
- **F9** opens the separate mixer. Drag a rotary balance control vertically
  or ride a channel/master fader. Shift-drag for precision, Esc cancels,
  double-click resets. The original 0–100 linear gain is displayed in dB.
  Right-click a channel gain or mute to create/edit automation. Click a bus
  name to inspect its instrument and inserts. The spectrum icon switches
  to the live analyzer. Use the mixer icon to get back. At compact widths
  the back arrow returns to the channel strips.
- **Add FX** appends an independent stereo effect on the selected channel
  or Master. Repeat up to 16 times. Expand **FX**, drag a row to reorder,
  click its power button to bypass it or drag its Mix knob to blend that
  processor alone. Open the **…** menu to insert, replace, duplicate
  or remove. The [rack guide](src/devices/README.md#effect-slots) describes
  the six effects, the instrument and playback limits.
- **File → Export audio or MIDI** (**Ctrl+Shift+R**) renders an arrangement,
  a placement's time span, or an inclusive range of bars. See
  [interchange and stem routing](desktop/EXPORT.md).

The headless Qt test uses the real Studio executable and temporary settings;
it drives editor widgets and renders to memory/files, not a physical audio
device. Run the same executable with --smoke-fx DIR to exercise ten Delay
inserts, reopen the project and compare the playback stream to the stereo
WAV from File → Export. Run `--smoke-library DIR` in a fresh output folder
for discovery, a Kinu project, screenshots and a verified 16-second bounce.
Use `--smoke-kinu DIR` to test both oscillator drops, start/loop and
matrix edits, instrument effects, portable preset recall after removing
the two original WAVs, and Play versus WAV export of the hybrid song.
These checks pull from the playback byte stream, not physical speakers.
Android and vendor editor windows are not part of this desktop experiment. See [interaction references](desktop/INTERACTION.md) and
[the original app icon](branding/README.md).

## Legacy Windows prototype

An eight-bar piano roll with a three-track arrangement and a device-independent C++20 renderer. Open the portable build by extracting the whole folder, then launching **Ayaori.exe**. No plug-ins or downloads are required. The initial song, *Night shuttle*, uses synthesized drums, bass and glass keys.

## Play a first idea

1. Press **Space** to play or pause; **Home** stops and rewinds. Click either ruler to seek. Drag the BPM readout vertically to change tempo (60–200). Playback loops all eight bars.
2. Select a track's A or B clip. Click an empty cell to hear and draw a note. Drag right as you draw to extend it. Drag an existing note to move it, or pull its right edge to resize. Scroll or press the up/down arrows to change pitch range. The keyboard strip auditions pitches.
3. Drag a velocity stem vertically. For a chord, select the desired note first. Right-click a note to remove it, or select it and press **Delete**. Escape cancels a drag. **Ctrl+Z / Ctrl+Y** undo and redo. **Snap** cycles through sixteenths, eighths and quarters.
4. **Copy A to B** replaces B with an independent copy. Mute with **M** on a track. **F9** opens the mixer: drag a gain fader there. **F7** toggles the expanded piano roll. Ghosts display overlapping pitch ranges of other tracks without taking clicks.
5. **Ctrl+N** starts empty. **Ctrl+S** saves a local .ayaori project; **Ctrl+Shift+S** saves a copy; **Ctrl+O** reopens. **File → Export → WAV** (Ctrl+E) renders the current eight bars to a stereo 48 kHz, 16-bit PCM WAV. At 120 BPM the file is exactly 16 seconds, with no tail.

## Automation clips

Right-click **BPM**, a **Gain** fader (F9), or a track **Mute** button. Choose **Create automation clip**. F8 toggles the automation pane. Each parameter can have one eight-bar clip, initially flat. Double-click it to open the common point editor. A left click on an automated control reveals the corresponding clip; right-click it to edit or remove automation. Removing it restores the manual value.

- Select a point to change it. Use bar and beat starting at 1, plus ticks 0–959. Choose a value in BPM (60–200), gain percent (0–100), or mute (0/1). Use **Update** to change the current point or **Add point** to insert at a new time.
- **Linear** ramps to the next value in musical time. **Hold** jumps at the next point. Mute always uses Hold. Clip endpoints stay at 1:1:0 and 9:1:0. Up to 256 points per clip.
- **Apply** commits the dialog as one undoable edit; **Cancel** discards it. Example: set the first tempo point to 120 and Hold, Update, then change bar to 5 and value to 80, Add point, Apply. The rendered file lasts 20 seconds instead of 16.
- v1 projects open without automation. Save to a new name to preserve the original: v2 saves cannot be opened in an older prototype.

## Build and test

CMake 3.20+ and a C++20 compiler. For x64 Windows with Visual Studio 2022 and the Windows SDK, run in a developer shell:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
Start-Process .\build\Release\Ayaori.exe -ArgumentList '--smoke' -Wait -PassThru
```

Use a clean working directory for the smoke run. Exit 0 means the Windows shell drew a note through the gesture handlers, undid and redid it, saved and read it back, rendered the edited WAV and captured the original arrangement through GDI+. Files: ayaori-smoke.ayaori, ayaori-smoke.wav, ayaori-smoke.png. It also dispatches F7/F9, context and double-click events, exercises the native point dialog via scripted controls, round-trips the three targets and produces additional piano, mixer and automation screenshots plus a 20-second automated export. It chooses the first context command automatically, without a human selecting a menu item. **No audio device** is opened in this mode. This is not a physical playback, mouse or latency test.

Linux headless build:

```sh
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux
ctest --test-dir build-linux --output-on-failure
```

Cross-build with a MinGW-w64 POSIX-thread compiler:

```sh
cmake -S . -B build-win -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++-posix -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres -DCMAKE_BUILD_TYPE=Release
cmake --build build-win
```

## Prototype boundaries

The Windows shell is a temporary Win32/GDI+ front end with a polling waveOut worker (requested format 48 kHz, stereo PCM16, four buffers of 512 frames). The GUI compiles bounded snapshots and retires old plans; the audio worker adopts them between blocks. The same absolute-time DSP drives playback and offline export. Gain or waveform edits can change discontinuously. The current drum mapping is kick at MIDI 36 and below, snare 37–40 and hat above. Use moderate listening volume.

The v2 .ayaori format is a restricted, canonical-order JSON manifest: 960 ticks per quarter, 4/4, two independent four-bar placements per track, integer sixteenths, up to 256 notes and 12 simultaneous voices per clip. Each note stores [id, start, duration, MIDI pitch, velocity]. A staging directory alongside the destination protects the previous save. Unknown schemas cannot be overwritten by project saves.

The legacy shell does not expose Studio's sampler, meter markers or desktop workspace. Neither shell implements arbitrary clip placement or launcher recording. Only Studio has the optional VST3 worker. See [architecture](ARCHITECTURE.md) and [roadmap](ROADMAP.md) for the longer-term Qt Quick design.

Original code, built-in demo and [Blender encoder artwork](KNOB.md): [GPL-3.0-only](LICENSE). The renderer and tests need no third-party SDK.
