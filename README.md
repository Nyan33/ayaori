# Ayaori Studio

Ayaori Studio is an offline digital audio workstation for writing with MIDI,
arranging samples and patterns, mixing tracks, and exporting a finished song.
It starts with an empty arrangement. No account is needed to make music, and
the download does not bundle third-party plug-ins.

![Ayaori Studio 1.0: Arrangement with patterns, gain automation, audio crossfades and the Project browser](docs/screenshots/studio-1.0-arrangement.png)

## Download or build

| Platform | How to get started |
| --- | --- |
| **Windows x64** | Download the portable Windows x64 ZIP from [Releases](https://github.com/Nyan33/ayaori/releases). Extract the entire ZIP and run `AyaoriStudio.exe`. If you need an unreleased build, sign in and download **AyaoriStudio-windows-x64** under **Artifacts** from a successful [Windows CI run on main](https://github.com/Nyan33/ayaori/actions/workflows/studio-smoke.yml?query=branch%3Amain). |
| **Linux** | [Build Studio from source](docs/LINUX.md). Follow the instructions for Ubuntu, Fedora, Arch or NixOS. There is no official Linux Studio ZIP. |
| **Android** | [Build the experimental ARM64 engine or diagnostic shell](docs/ANDROID.md). The full Studio editor is not available as an APK. |

## Make your first loop

1. **Start with sound.** Open **File → Open demo** to hear an example, drag a WAV
   from the browser, or add an installed instrument with **Add → Add Plug-in…**
   (**Ctrl+Shift+T**). You can also drag an instrument onto the arrangement.
2. **Write and arrange.** Double-click the grid to write in Piano Roll. Click
   or drag the Arrangement ruler to seek; **Ctrl+drag** to loop a range. Extend a trimmed pattern to
   reveal the hidden notes; keep dragging to loop the source. **Shift+drag**
   repeats only the visible section. The opening eight-bar view is not a song
   length limit.
3. **Mix and automate.** Press **F9** for the mixer. Stack effects, adjust Mix
   or Bypass on each slot, and open an effect editor in its own window.
   Right-click an automatable control and choose **Create automation clip**.
4. **Save and export.** **Ctrl+S** creates a named project folder on first save.
   **File → Export audio or MIDI** (**Ctrl+Shift+R**) opens export. The Windows
   package can write WAV, FLAC, MP3 and Ogg Opus; you can also export stems or
   MIDI. **F11** opens optional project information and artwork.

[Shortcuts and controls](docs/WORKSPACE.md) · [Piano Roll and Arrangement](desktop/PLAYLIST.md) · [Export options](desktop/EXPORT.md)

## Work with audio and projects

- **Fades and crossfades.** Drag a clip's fade handles to set its length, or drag the curve to
  change its shape. The affected part of the waveform dims as you drag, without
  dimming the title. Turn on **Project → Auto crossfade** to blend clips
  that overlap on the same row. [Fade controls](desktop/PLAYLIST.md#fades-and-crossfades)
- **Project browser.** **Browser → Project** lists the song's audio, patterns
  and automation. Reuse a pattern across instrument tracks or choose
  **Duplicate Pattern** to edit a variation independently. Removing a clip
  from the arrangement does not delete its source.
- **Portable projects.** Enable **Copy audio and SoundFonts** and share the
  whole project folder, not just the `.ayaori` file. Supported Kinu and NoRef
  banks travel with the project. Set optional 30-minute backups in Project
  Settings. If audio or a plug-in goes missing, Studio points it out and
  lets you relink it without discarding the arrangement.

[Project folders, backups and recovery](docs/PROJECTS.md) · [Project format](desktop/FORMAT.md)

## Add plug-ins

Download an instrument or effect separately, extract the archive, and keep
its `.ayplug` or `.vst3` bundle intact. In **Options → Plug-in folders** add
the folder that contains the bundle, then choose **Apply and rescan**.
The Add menu lists instruments; the mixer picker lists effects. Only
approve plug-ins you trust.

| Project | What it does |
| --- | --- |
| [Kinu](https://github.com/Nyan33/ayaori-kinu) | Wavetable and sample synth |
| [Noire 六](https://github.com/Nyan33/ayaori-noire-roku) | Six-string electric guitar |
| [Ivory Cart](https://github.com/Nyan33/ayaori-ivory-cart) | SoundFont 2 player |
| [NoRef](https://github.com/Nyan33/ayaori-noref) | Vocal chromatic generator and slice editor |
| [Ginny](https://github.com/Nyan33/ayaori-ginny) / [Nessie](https://github.com/Nyan33/ayaori-nessie) | Mega Drive FM/PSG and NES APU instruments |
| [Neptunia](https://github.com/Nyan33/ayaori-neptunia) | Vocal pitch and formant processor |
| [Blanc Forge](https://github.com/Nyan33/ayaori-blanc-forge) | Physically modeled drums and interactive 3D editor (Windows and Linux x86_64) |
| [Vesper Veil](https://github.com/Nyan33/ayaori-vesper-veil) | Sampled chamber choir with silent syllable keyswitches (Windows and Linux x86_64) |
| [Ayaori Plugin SDK](https://github.com/Nyan33/ayaori-plugin-sdk) | AyPlug SDK, examples and reference host |

Check each plug-in's downloads for the matching platform and host version.
The [AyPlug guide](desktop/AYPLUG.md) covers installation, ABI 2 and editor
permissions. Older Ginny and Nessie ABI 1 packages use the
[separate chip host](native/README.md).

The Windows CI package includes an **experimental VST3 worker**. On Linux,
[enable it at build time](docs/LINUX.md#optional-vst3-worker). It supports
live keyboard monitoring and limited arrangement playback and export via a
render cache. See [supported routing, editor behavior and limits](experiments/vst3-host/README.md).
VST2 is not supported.

## Screenshots and development

| Piano Roll | Mixer |
| --- | --- |
| [![Piano Roll with scale guides, ghost notes and velocity](docs/screenshots/studio-1.0-piano-roll.png)](docs/screenshots/studio-1.0-piano-roll.png) | [![Mixer with Pre-Master routing, effects, and live meters](docs/screenshots/studio-1.0-mixer.png)](docs/screenshots/studio-1.0-mixer.png) |

Screenshots from Ayaori Studio 1.0.0 on Qt/Linux.

The Studio build uses C++20, CMake 3.25+ and Qt 6.5+ (Widgets, Concurrent,
Multimedia, Network and Test). On Linux see the [build guide](docs/LINUX.md).
On Windows use Visual Studio 2022 x64 and matching MSVC Qt, or follow the
[Windows CI workflow](.github/workflows/studio-smoke.yml) for the portable build.

[Architecture](ARCHITECTURE.md) · [Roadmap](ROADMAP.md) · [Contributor notes](AGENTS.md) · [GPLv3 license](LICENSE) · [Third-party notices](desktop/THIRD_PARTY.md)
