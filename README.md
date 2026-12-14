# Ayaori Studio

Ayaori is a small, offline digital audio workstation. Sketch a part in the
piano roll, loop it across the arrangement, automate a synth or mixer
control and export the song as WAV, stems or MIDI. The built-in sounds
work without a plug-in, an account or a network connection.

![Arrangement with looping patterns, inline automation and the browser](docs/screenshots/arrangement.png)

## Run it

GitHub Actions builds and packages **Windows x64 only**. Linux and
Android are experimental local builds for contributors.

| Platform | What you can run |
| --- | --- |
| **Windows x64** | Open a successful [Windows Studio build](https://github.com/Nyan33/ayaori/actions/workflows/studio-smoke.yml?query=branch%3Amain), sign in to download **AyaoriStudio-windows-x64** under Artifacts, extract the entire ZIP and run `AyaoriStudio.exe`. [Requirements](desktop/THIRD_PARTY.md) |
| **Linux** | [Build the Qt editor locally](#build-the-studio) with CMake and Ninja. No proprietary SDK is required. |
| **Android** | [Cross-compile the ARM64 engine or build the diagnostic shell](docs/ANDROID.md). The full editor is **not** available as an APK. |

The editor starts with an empty arrangement. Add up to **16 instrument
tracks** with two independent pattern sources per track. The eight bars
on screen are just a view. New songs follow the last populated pattern or
automation clip, independently from the playback loop. **Ctrl+G** jumps
to a bar, **Ctrl+0** fits the song, and a pattern's context menu can move
or repeat it by bar number. [Timeline controls and limits](desktop/PLAYLIST.md#arrange-a-longer-song).
In either editor **middle-drag** pans both axes. Piano Roll covers
**C0–B7** (MIDI 12–107); writing past a plain pattern extends that
phrase without changing the playback loop. [Writing notes and longer
phrases](desktop/PLAYLIST.md#write-and-edit-notes).
Use **File → Open demo** to hear an example.
Save a copy before opening a project across versions. The smaller [Win32 reference app](docs/LEGACY.md)
is not the Studio editor.

## Make a first loop

1. Click **+** above the track headers (**Ctrl+Shift+T**) and choose **Bass**.
   Or search the **Plug-ins** sidebar and press **Enter** for a new track.
   Use **Replace · Bass** only when you want to change that track's sound.
2. Double-click the grid where you want to write. With the pencil (**B**),
   click to add and hear a note, drag its body to move it, drag the right edge
   to resize, or right-click to erase. **V** selects without adding or erasing.
   Pick a root and scale for guidance. Pitch snap is a separate switch;
   changing the key never transposes existing notes.
3. **F7** returns to the arrangement. Drag across its ruler to loop a range.
   To repeat a pattern, drag its right edge. **Ctrl+D** makes an independent
   copy in the other slot.
4. Right-click a track header and choose **Create automation clip**. Move
   the curve in the arrangement or double-click it for exact point values.
   **F9** opens the mixer. Click the next numbered slot on Master to add an
   effect. Each slot has independent bypass and Mix. Click two effect
   names to adjust their windows side by side.
5. Save, then use **File → Export audio or MIDI** (**Ctrl+Shift+R**).
   The Windows ZIP includes a hybrid Kinu project and a portable preset in
   `Examples/`.

[All shortcuts and gestures](docs/WORKSPACE.md) · [Project format](desktop/FORMAT.md) · [Export and stems](desktop/EXPORT.md)

### Sound and mixing

| [Kinu: two sample or wavetable layers](desktop/LIBRARY.md) | [Mixer: up to 16 built-in inserts per channel](src/devices/README.md#effect-slots) |
| --- | --- |
| [![Kinu with two loaded samples, loop points, envelope and filter](docs/screenshots/kinu.png)](docs/screenshots/kinu.png) | [![Ten independent delays, one bypassed and another at 30 percent Mix](docs/screenshots/mixer.png)](docs/screenshots/mixer.png) |

[Full-screen piano roll](docs/screenshots/piano-roll.png) · [Automation clips](docs/screenshots/automation.png) · [Bars 129–136, with a two-bar loop and eight bars of gain automation](docs/screenshots/timeline.png).
All six captures come from the running editor on Linux with Qt’s offscreen backend.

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

### Vocal pitch routing

Assign a short WAV to an empty track, right-click its empty A pattern and
choose **Place WAV at original pitch in A**. Add **MIDI Out** as a second
instrument, draw a melody on it, then use **F9** to insert **Neptunia**
on the **audio** channel. Match the two ports. For automatic tuning
between MIDI notes, enable **Auto** and select a tonic and scale. Held
notes override the key. No external plug-in is needed. [Try the example and controls](desktop/NEPTUNIA.md).

### External instruments

For native **.ayplug** MIDI instruments, extract the package, add its parent in
**Options → Plug-in folders**, then choose the instrument from **+**. Review
the processor and optional editor before allowing native code. [Install, use
and relink an instrument](desktop/AYPLUG.md).

**Try a guitar.** Download [Noire 六 v1.0.0](https://github.com/Nyan33/ayaori-noire-roku/releases/tag/v1.0.0)
separately. For Windows x64, extract `NoireSix-1.0.0-windows-x86_64.zip` in
full. Add the folder **containing** `NoireSix.ayplug` and choose **Apply
and rescan**. Press **Ctrl+Shift+T**, search for **Noire Six**, and check
the path and hashes before approving the instrument. Its editor needs
separate permission. Draw **E2** (MIDI 40) or try `Demo/First-Take.ayaori`
from the guitar ZIP. This needs Studio's **project v15** native host, not
the older alpha.2 build. [Installation and controls](https://github.com/Nyan33/ayaori-noire-roku/blob/v1.0.0/INSTALL.md).

The [optional VST3 worker](experiments/vst3-host/README.md) is included in
the Windows test package. On Linux, [enable it at configure time](docs/LINUX.md#optional-vst3-worker).
In **Options → Plug-in folders** add a folder, then select a **trusted**
local instrument from **+** above the track headers. Scanning does not run plug-ins.
**Project → VST3** contains relinking and parameter controls. Use **Ctrl+K**
for live keyboard monitoring. Studio uses a
render cache for arrangement playback and export, not the live monitor.
This path has limits: 30 seconds of arrangement playback, one external instrument and one
zero-latency stereo insert per track, no embedded vendor editor, no VST2.
No third-party instrument is distributed with the app.

## Related projects

- [Ayaori Plugin SDK](https://github.com/Nyan33/ayaori-plugin-sdk) — native AyPlug SDK, examples and reference host.
- [Kinu](https://github.com/Nyan33/ayaori-kinu) — use the built-in synth and load its portable `.kinu` sounds in Studio. The separate module needs a media-bank host.
- [Noire 六](https://github.com/Nyan33/ayaori-noire-roku) — external six-string guitar with an optional interactive editor.
- [Nessie](https://github.com/Nyan33/ayaori-nessie) — NES-style APU instrument.
- [Ginny](https://github.com/Nyan33/ayaori-ginny) — Mega Drive FM and PSG instrument.
- [Neptunia](https://github.com/Nyan33/ayaori-neptunia) — note-driven vocal pitch and formant processor; also bundled in Studio.
- [NoRef](https://github.com/Nyan33/ayaori-noref) — vocal chromatic generator and slice editor.

Use the [separate chip host](native/README.md) to play Nessie and Ginny.
Studio's native host supports compatible ABI 2 instruments, not all packages.
AyPlug and VST3 are different formats.

[Architecture](ARCHITECTURE.md) · [Roadmap and evidence](ROADMAP.md) · [Contributing](AGENTS.md) · [Studio license](LICENSE) · [Component notices](desktop/THIRD_PARTY.md)
