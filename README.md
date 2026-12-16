# Ayaori Studio

Ayaori is a small, offline digital audio workstation. Sketch a part in the
piano roll, loop it across the arrangement, automate a synth or mixer
control and export the song as WAV, stems or MIDI. **Studio ships without
plug-ins.** Start with [a downloaded instrument](#external-instruments),
your own WAV or SF2, or **File → Open demo**. No account is needed to
make music offline.

![Arrangement with looping patterns, inline automation and the browser](docs/screenshots/arrangement.png)

## Run it

GitHub Actions builds and packages **Windows x64 only**. On Linux, build
Studio from source. Android is an experimental engine and diagnostic shell,
not a Studio release.

| Platform | What you can run |
| --- | --- |
| **Windows x64** | Open a successful [Windows Studio build](https://github.com/Nyan33/ayaori/actions/workflows/studio-smoke.yml?query=branch%3Amain), sign in to download **AyaoriStudio-windows-x64** under Artifacts, extract the entire ZIP and run `AyaoriStudio.exe`. [Requirements](desktop/THIRD_PARTY.md) |
| **Linux** | [Build and launch Studio from source](docs/LINUX.md) on Ubuntu, Fedora, Arch or NixOS. There is no Linux Studio ZIP; VST3 support is optional. |
| **Android** | [Cross-compile the ARM64 engine or build the diagnostic shell](docs/ANDROID.md). The full editor is **not** available as an APK. |

The editor starts with an empty arrangement. Add up to **16 instrument
tracks** with two pattern slots per track. Share a pattern between tracks
or duplicate it for an independent variation. The eight bars
on screen are just a view. New songs follow the last populated pattern or
automation clip, independently from the playback loop. **Ctrl+G** jumps
to a bar, **Ctrl+0** fits the song, and a pattern's context menu can move
or repeat it by bar number. [Timeline controls and limits](desktop/PLAYLIST.md#arrange-a-longer-song).
In either editor **middle-drag** pans both axes. Piano Roll covers
**C0–B7** (MIDI 12–107); writing past a plain pattern extends that
phrase without changing the playback loop. [Writing notes and longer
phrases](desktop/PLAYLIST.md#write-and-edit-notes).
Use **File → Open demo** to hear an example.

**Ctrl+S** creates a [named project folder](docs/PROJECTS.md) on first save.
To share the song, collect its audio and SoundFonts, then copy the entire
folder. Open **Browser → Project** to reuse patterns, audio and automation.

Save a copy before opening a project across versions. The smaller [Win32 reference app](docs/LEGACY.md)
is not the Studio editor.

## Make a first loop

1. Double-click a short WAV in **Files**. Or choose **Add → Add Plug-in…**
   (**Ctrl+Shift+T**, also **+** above the track headers) and pick an
   installed instrument by name. Dragging one from **Plug-ins** onto the
   empty arrangement creates a track too. **Replace · [track]** changes
   the sound on an existing track.
2. Double-click the grid where you want to write. With the pencil (**B**),
   click to add and hear a note, drag its body to move it, drag the right edge
   to resize, or right-click to erase. **V** selects without adding or erasing.
   Pick a root and scale for guidance. Pitch snap is a separate switch;
   changing the key never transposes existing notes.
3. **F7** returns to the arrangement. Drag across its ruler to loop a range.
   Drag the right edge to reveal trimmed notes, then loop the source.
   **Shift+drag** repeats just the visible part of a trimmed pattern.
   In Arrangement **Ctrl+D** copies the pattern to the free slot. In
   Piano Roll it repeats **selected notes**; use **Ctrl+Shift+D** for the pattern.
4. Right-click a track header and choose **Create automation clip**. Move
   the curve in the arrangement or double-click it for exact point values.
   **F9** opens the mixer. **Tab** on the canvas switches views. Select
   Master and use **Mixer tools…** to add a processor. Each slot has its
   own bypass and Mix. Click two effect names to adjust them side by side.
   For a shared submix, [route tracks through a bus](docs/WORKSPACE.md#mixer).
5. Set optional tags and artwork in **Project Info** (**F11**). Save, then
   use **File → Export audio or MIDI** (**Ctrl+Shift+R**). The packaged
   Windows build can write WAV, FLAC, MP3 and Ogg Opus in one pass.
   Private project notes stay in the project.

[All shortcuts and gestures](docs/WORKSPACE.md) · [Project format](desktop/FORMAT.md) · [Export and stems](desktop/EXPORT.md)

### Sound and mixing

| [Existing Kinu project: two sample or wavetable layers](desktop/LIBRARY.md) | [Mixer: up to 16 internal processors per channel](src/devices/README.md#effect-slots) |
| --- | --- |
| [![Kinu with two loaded samples, loop points, envelope and filter](docs/screenshots/kinu.png)](docs/screenshots/kinu.png) | [![Ten independent delays, one bypassed and another at 30 percent Mix](docs/screenshots/mixer.png)](docs/screenshots/mixer.png) |

[Full-screen piano roll](docs/screenshots/piano-roll.png) · [Automation clips](docs/screenshots/automation.png) · [Bars 129–136, with a two-bar loop and eight bars of gain automation](docs/screenshots/timeline.png).
All six captures come from the running editor on Linux with Qt’s offscreen backend.

## Build the Studio

Use a C++20 compiler, CMake 3.25+, Ninja and Qt 6.5+ with Widgets, Concurrent,
Multimedia, Network and Test. See [Linux setup](docs/LINUX.md) for your
distribution's dependencies, Qt selection and a per-user launcher.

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

**Where do I get plug-ins?** [Noire 六](https://github.com/Nyan33/ayaori-noire-roku/releases/tag/v1.0.0)
is a compatible guitar to try. See [the full project list](#related-projects)
for the other instruments, editors and their host requirements. A project
link alone does **not** mean its download works in this version of Studio.

1. Extract the ZIP for your OS and CPU. Keep each `.ayplug` or `.vst3`
   bundle together. Do not select the ZIP or copy out a bare DLL.
2. **Options → Plug-in folders → Add folder…**: select the containing
   folder, then **Apply and rescan**. You can also use the gear in the
   picker. No search or scan downloads anything or approves native code.
3. **Add → Add Plug-in…** lists instruments. The mixer's **+ Plug-in…**
   lists effects on supported tracks. Search matches names, not presets,
   vendors, file paths or sound categories. To see why something is
   missing, check **Plug-ins → Unavailable** in the browser.
4. Review the path and build before approving a load. An AyPlug processor
   runs **inside Studio**. Its optional editor needs separate consent.
   [Installation, trust and recovery](desktop/AYPLUG.md).

This **Studio development build** hosts **AyPlug ABI 2 MIDI instruments**.
External banks, the shared `.aypreset` format and optional SDK 2.2 editor
services require this host (project v17 with `nativeMedia`), not an older
Studio release or just the SDK. Verified in Linux x64 Studio with Qt 6.8.2
offscreen; native Windows verification is pending. These changes do not
update previously published Studio or plug-in ZIPs. Existing songs
with Kinu, Neptunia or older generators retain their sound and editors;
these are not plug-ins supplied to a new project. **Add → MIDI Out** is
silent routing, and **Mixer tools** contains Studio’s own processors.
Neither appears in plug-in search.

**Try a guitar.** Download [Noire 六 v1.0.0](https://github.com/Nyan33/ayaori-noire-roku/releases/tag/v1.0.0)
separately. For Windows x64, extract `NoireSix-1.0.0-windows-x86_64.zip` in
full. Add the folder **containing** `NoireSix.ayplug` and choose **Apply
and rescan**. Press **Ctrl+Shift+T**, search for **Noire Six**, and check
the path and hashes before approving the instrument. Its editor needs
separate permission. Draw **E2** (MIDI 40) or try `Demo/First-Take.ayaori`
from the guitar ZIP. This needs Studio's **project v15 or later** native host, not
the older alpha.2 build. [Installation and controls](https://github.com/Nyan33/ayaori-noire-roku/blob/v1.0.0/INSTALL.md).

The [optional VST3 worker](experiments/vst3-host/README.md) is included in
the Windows test package. On Linux, [enable it at configure time](docs/LINUX.md#optional-vst3-worker).
In **Options → Plug-in folders** add a folder, then select a **trusted**
local instrument from **+** above the track headers. For a bundle without
type metadata, use **Unclassified VST3…** from the appropriate picker;
it is checked only after confirmation, not offered as both types.
**Project → VST3** contains relinking and parameter controls. Use **Ctrl+K**
for live keyboard monitoring. Studio uses a
render cache for arrangement playback and export, not the live monitor.
This path has limits: 30 seconds of arrangement playback, one external instrument and one
zero-latency stereo insert per supported track, no embedded vendor editor,
no VST2. Master, group buses, MIDI Out and AyPlug instruments don't accept
VST3 inserts.
No third-party instrument is distributed with the app.

## Related projects

- [Ayaori Plugin SDK](https://github.com/Nyan33/ayaori-plugin-sdk) — native AyPlug SDK, examples and reference host.
- [Kinu](https://github.com/Nyan33/ayaori-kinu) — the external instrument loads Kinu banks and compatible factory presets. [Open an existing Kinu song](desktop/LIBRARY.md#existing-kinu-projects) to edit its embedded synth.
- [Noire 六](https://github.com/Nyan33/ayaori-noire-roku) — external six-string guitar with an optional interactive editor.
- [Nessie](https://github.com/Nyan33/ayaori-nessie) — NES-style APU instrument.
- [Ginny](https://github.com/Nyan33/ayaori-ginny) — Mega Drive FM and PSG instrument.
- [Neptunia](https://github.com/Nyan33/ayaori-neptunia) — vocal pitch and formants. Add the external ABI 2 effect from the Mixer effects picker; the compatible build opens in a separate window. [Existing Studio vocal projects](desktop/NEPTUNIA.md) keep their processor.
- [Ivory Cart](https://github.com/Nyan33/ayaori-ivory-cart) — open a local SoundFont 2 bank from the cartridge.
- [NoRef](https://github.com/Nyan33/ayaori-noref) — vocal chromatic generator and slice editor.

Nessie and Ginny **ABI 2** candidates open in Studio. Older **ABI 1**
packages still need the [separate chip host](native/README.md).
AyPlug and VST3 are different formats.

[Architecture](ARCHITECTURE.md) · [Roadmap and evidence](ROADMAP.md) · [Contributing](AGENTS.md) · [Studio license](LICENSE) · [Component notices](desktop/THIRD_PARTY.md)
