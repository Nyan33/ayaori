# Ayaori · Windows prototype

An eight-bar piano roll with a three-track arrangement and a device-independent C++20 renderer. Open the portable build by extracting the whole folder, then launching **Ayaori.exe**. No plug-ins or downloads are required. The initial song, *Night shuttle*, uses synthesized drums, bass and glass keys.

## Device rack

This branch also builds **AyaoriRack**, an optional standalone Qt 6.5+
Widgets and Multimedia host for the [instruments and effects](src/devices/README.md).
It opens a ready-to-play mix with an original two-patch SoundFont. Edit
track and master inserts, save the project and export a WAV without a plug-in
host. The rack is not yet embedded in the separate desktop branch or the
old Win32 piano roll.

**Try the mixer:** select **Bass → + Add FX → Stereo delay**, or use
the row menu to duplicate a setting. Each track and Master can run up to
**16** effects in order, including repeated instances. Drag a row to move
it, switch its power to bypass it, or drag its small **Mix** knob to blend
only that insert. Click the **FX** count to expand the list. See the
[signal path, keyboard controls and ten-delay test](src/devices/README.md#effect-slots).
Ordered projects use schema 6. Work on a copy of older sessions.

```sh
cmake -S . -B build-rack -DCMAKE_BUILD_TYPE=Release -DAYAORI_DEVICE_RACK=ON
cmake --build build-rack --parallel
ctest --test-dir build-rack --output-on-failure
./build-rack/src/devices/ui/AyaoriRack
```

Set `CMAKE_PREFIX_PATH` to your Qt installation if it is not discovered.
Qt Test is used for widget checks; omit it with `-DAYAORI_RACK_TESTS=OFF`.
On a multi-configuration generator, select the Release configuration for
build and test; the executable will be in a `Release` subfolder. The original
Windows prototype below remains separate.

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

This is not yet a full DAW. The standalone rack runs under Linux, but this branch has no integrated Linux arrangement editor, Android GUI, arbitrary clip placement, launcher, time-signature markers, audio recording or VST host. See [architecture](ARCHITECTURE.md) and [roadmap](ROADMAP.md) for the longer-term Qt Quick design.

Original code, built-in demo and [Blender encoder artwork](KNOB.md): [GPL-3.0-only](LICENSE). The renderer and tests need no third-party SDK.
