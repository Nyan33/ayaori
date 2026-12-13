# Ayaori Studio

Ayaori is a small, offline digital audio workstation. Sketch a part in the
piano roll, loop it across the arrangement, automate a synth or mixer
control and export the song as WAV, stems or MIDI. The built-in sounds
work without a plug-in, an account or a network connection.

![Arrangement with looping patterns, the browser and the lead piano roll](docs/screenshots/arrangement.png)

## Run it

GitHub Actions builds and packages **Windows x64 only**. Linux and
Android are experimental local builds for contributors.

| Platform | What you can run |
| --- | --- |
| **Windows x64** | Open a successful [Windows Studio build](https://github.com/Nyan33/ayaori/actions/workflows/studio-smoke.yml?query=branch%3Amain), sign in to download **AyaoriStudio-windows-x64** under Artifacts, extract the entire ZIP and run `AyaoriStudio.exe`. [Requirements](desktop/THIRD_PARTY.md) |
| **Linux** | [Build the Qt editor locally](#build-the-studio) with CMake and Ninja. No proprietary SDK is required. |
| **Android** | [Cross-compile the ARM64 engine or build the diagnostic shell](docs/ANDROID.md). The full editor is **not** available as an APK. |

This development build has a three-track arrangement. Keep backups when
opening projects across versions. The smaller [Win32 reference app](docs/LEGACY.md)
is not the Studio editor.

## Make a first loop

1. Open a pattern with **F7** or double-click it. Draw with **B**, select
   with **V**, erase with **E**. Drag the velocity stems under the notes.
2. Set the loop end on the piano ruler, then extend the pattern’s right
   edge in the arrangement. **Ctrl+D** makes an independent copy.
3. Press **Ctrl+B** to browse sounds. Choose **Kinu** under Plug-ins or
   load a short WAV or SoundFont. Open **F8** for automation and **F9**
   for the mixer. Every insert has its own bypass and Mix control.
4. Save the project, then use **File → Export audio or MIDI** (**Ctrl+Shift+R**).
   The Windows ZIP includes a hybrid Kinu project and a portable preset in
   `Examples/`.

[All shortcuts and gestures](docs/WORKSPACE.md) · [Project format](desktop/FORMAT.md) · [Export and stems](desktop/EXPORT.md)

### Sound and mixing

| [Kinu: two sample or wavetable layers](desktop/LIBRARY.md) | [Mixer: up to 16 built-in inserts per channel](src/devices/README.md#effect-slots) |
| --- | --- |
| [![Kinu with two loaded samples, loop points, envelope and filter](docs/screenshots/kinu.png)](docs/screenshots/kinu.png) | [![Ten independent delays, one bypassed and another at 30 percent Mix](docs/screenshots/mixer.png)](docs/screenshots/mixer.png) |

[Full-screen piano roll](docs/screenshots/piano-roll.png) · [Automation lanes](docs/screenshots/automation.png).
All five captures come from the running editor on Linux with Qt’s offscreen backend.

## Build the Studio

Use a C++20 compiler, CMake 3.25+, Ninja and Qt 6.5+ with Widgets, Concurrent,
Multimedia and Test. See [Linux setup](docs/LINUX.md) for dependencies,
how to choose a Qt installation and how to build without the UI.

```sh
cmake -S . -B build-studio -G Ninja -DCMAKE_BUILD_TYPE=Release -DAYAORI_DESKTOP=ON
cmake --build build-studio --parallel 3
ctest --test-dir build-studio --output-on-failure --no-tests=error
./build-studio/desktop/AyaoriStudio
```

On Windows use an x64 tools prompt with Visual Studio 2022 and the matching
MSVC Qt SDK on `PATH`. With the Visual Studio generator use
`-G "Visual Studio 17 2022" -A x64` instead of `-G Ninja`, pass
`--config Release` to the build and `-C Release` to CTest, then run
`build-studio/desktop/Release/AyaoriStudio.exe`. The
[workflow](.github/workflows/studio-smoke.yml) also stages and tests a
portable folder without the Qt SDK on `PATH`.

### External instruments

The [optional VST3 worker](experiments/vst3-host/README.md) is included in
the Windows test package. On Linux, [enable it at configure time](docs/LINUX.md#optional-vst3-worker).
Select a **trusted** local instrument in **Project → Attach / relink VST3
instrument**. Use **Ctrl+K** for live keyboard monitoring. Studio uses a
render cache for arrangement playback and export, not the live monitor.
This path has limits: short arrangements, one external instrument and one
zero-latency stereo insert per track, no embedded vendor editor, no VST2.
No third-party instrument is distributed with the app.

## Related projects

- [Ayaori Plugin SDK](https://github.com/Nyan33/ayaori-plugin-sdk) — native AyPlug SDK, examples and reference host.
- [Nessie](https://github.com/Nyan33/ayaori-nessie) — NES-style APU instrument.
- [Ginny](https://github.com/Nyan33/ayaori-ginny) — Mega Drive FM and PSG instrument.
- [NoRef](https://github.com/Nyan33/ayaori-noref) — vocal chromatic generator and slice editor.

Use the [separate chip host](native/README.md) to play Nessie and Ginny.
An `.ayplug` entry in Studio’s catalog is inventory, not a promise that
the editor can run that module. AyPlug and VST3 are different formats.

[Architecture](ARCHITECTURE.md) · [Roadmap and evidence](ROADMAP.md) · [Contributing](AGENTS.md) · [GPL-3.0-only](LICENSE)
