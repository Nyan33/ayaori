# Ayaori · Windows prototype

An eight-bar piano roll with a three-track arrangement and a device-independent C++20 renderer. Open the portable build by extracting the whole folder, keeping **Ayaori.exe** and **ayaori-knob.png** together. No plug-ins or downloads are required. The initial song, *Night shuttle*, uses synthesized drums, bass and glass keys.

## Play a first idea

1. Press **Space** to play or pause; **Home** stops and rewinds. Click either ruler to seek. Drag the BPM readout vertically to change tempo (60–200). Playback loops all eight bars.
2. Select a track's A or B clip. Click an empty cell to hear and draw a note. Drag right as you draw to extend it. Drag an existing note to move it, or pull its right edge to resize. Scroll or press the up/down arrows to change pitch range. The keyboard strip auditions pitches.
3. Drag a velocity stem vertically. For a chord, select the desired note first. Right-click a note to remove it, or select it and press **Delete**. Escape cancels a drag. **Ctrl+Z / Ctrl+Y** undo and redo. **Snap** cycles through sixteenths, eighths and quarters.
4. **Copy A to B** replaces B with an independent copy. Mute with **M** on a track; drag the graphite knob vertically to change its level. Ghosts display overlapping pitch ranges of other tracks without taking clicks.
5. **Ctrl+N** starts empty. **Ctrl+S** saves a local .ayaori project; **Ctrl+Shift+S** saves a copy; **Ctrl+O** reopens. **Ctrl+E** renders the current eight bars to a stereo 48 kHz, 16-bit PCM WAV. At 120 BPM the file is exactly 16 seconds, with no tail.

## Build and test

CMake 3.20+ and a C++20 compiler. For x64 Windows with Visual Studio 2022 and the Windows SDK, run in a developer shell:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
Start-Process .\build\Release\Ayaori.exe -ArgumentList '--smoke' -Wait -PassThru
```

Use a clean working directory for the smoke run. Exit 0 means the Windows shell loaded the atlas, drew a note through the gesture handlers, undid and redid it, saved and read it back, rendered the edited WAV and captured the original arrangement through GDI+. Files: ayaori-smoke.ayaori, ayaori-smoke.wav, ayaori-smoke.png. **No audio device** is opened in this mode. This is not a physical playback, mouse or latency test.

Linux headless build:

```sh
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux
ctest --test-dir build-linux --output-on-failure
```

Cross-build with a MinGW-w64 POSIX-thread compiler:

```sh
cmake -S . -B build-win -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++-posix -DCMAKE_BUILD_TYPE=Release
cmake --build build-win
```

## Prototype boundaries

The Windows shell is a temporary Win32/GDI+ front end with a polling waveOut worker (requested format 48 kHz, stereo PCM16, four buffers of 512 frames). The GUI compiles bounded snapshots and retires old plans; the audio worker adopts them between blocks. The same absolute-time DSP drives playback and offline export. Gain or waveform edits can change discontinuously. The current drum mapping is kick at MIDI 36 and below, snare 37–40 and hat above. Use moderate listening volume.

The v1 .ayaori format is a restricted, canonical-order JSON manifest: 960 ticks per quarter, 4/4, two independent four-bar placements per track, integer sixteenths, up to 256 notes and 12 simultaneous voices per clip. Each note stores [id, start, duration, MIDI pitch, velocity]. A staging directory alongside the destination protects the previous save. Unknown schemas cannot be overwritten by project saves.

This is not yet a full DAW. No Linux or Android GUI, touch layout, sample import, arbitrary clip placement, launcher, automation, recording or VST host in this slice. See [architecture](ARCHITECTURE.md) and [roadmap](ROADMAP.md) for the longer-term Qt Quick design.

Original code, built-in demo and [Blender encoder artwork](KNOB.md): [GPL-3.0-only](LICENSE). The renderer and tests need no third-party SDK.
