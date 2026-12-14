# Ayaori native instruments · experiment 0.1

Open the real **Nessie** and **Ginny** native modules, play a channel, edit
its cartridge and render a cue. No Wine, VST host, ROM, firmware, network
access or audio device is required for an offline render. This optional
directory links the same engine as Studio but builds separate tools.
`ay-song` accepts **only v1/v2** projects; it rejects later layouts before
rendering rather than silently dropping their edits.

This is the original **ABI 1** chip-instrument host, not a way to install
plugins in the Studio mixer. For new plugins use the separate
[Ayaori Plugin SDK](https://github.com/Nyan33/ayaori-plugin-sdk).
ABI 2 modules cannot be loaded by this host.

- [ABI 1](ABI.md) · [C header](include/ayplug.h) · [chip references](RESEARCH.md)
- [Session bridge](host/song.hpp) · [bounded MIDI reader](host/midi.hpp)
- [Qt panel API](editor/panel.hpp) · [original example score](host/demo.cpp)

## Build from three trusted source directories

Use a 64-bit C++20 and C11 toolchain, CMake 3.20+ and a native build tool.
Place this checkout and the `ayaori-nessie` and `ayaori-ginny` checkouts
side by side. From this checkout's **repository root**, run:

```sh
cmake -DOUT=build-native -P native/verify.cmake
```

This does not fetch dependencies. It compiles both packages and executes
their CPU/DSP tests, then builds the host, loads the actual modules and
runs the entry-point suite. Optional arguments, placed **before** `-P`:

- `-DEDITOR=ON` for Qt 6.5+ Widgets, Multimedia and Test, with JPEG support.
  Set `CMAKE_PREFIX_PATH` in your environment to a local Qt installation.
- `-DNESSIE=/absolute/path` and `-DGINNY=/absolute/path` for other source paths.
- `-DGENERATOR=Ninja -DJOBS=4` for a particular generator or parallelism.
  Multi-config generators put executables under `host/Release`.

Run **only local, trusted, immutable builds**. The first-party loader accepts
an absolute canonical package directory and a separate expected SHA-256 of
the binary. Below the local build's pin file is the record of a build you
controlled. A pin distributed alongside an unknown binary is not proof of
authenticity. The image and licenses are outside that binary digest. Native
code runs **in process**, with no hostile-code isolation.

## Play the eight-bar example

Single-config shell example (use `ginny/Ginny` in place of `nessie/Nessie`
for the second arrangement). Choose new output paths; renders do not
overwrite an existing WAV.

```sh
B="$(cd build-native && pwd -P)"
P="$B/nessie/Nessie.ayplug"
PIN="$(cat "$P.sha256")"
"$B/host/ay-probe" "$P" "$PIN"
"$B/host/ay-demo" "$P" "$PIN" split
"$B/host/ay-midi" "$P" "$PIN" split.mid split.aypreset split.wav
"$B/host/ay-song" "$P" "$PIN" v1.ayaori 3 1 2 session.wav
"$B/host/ay-studio" "$P" "$PIN"    # optional Qt build
```

Windows PowerShell after a multi-config x64 build:

```powershell
$B = (Resolve-Path .\build-native).Path
$P = (Resolve-Path "$B\ginny\Ginny.ayplug").Path
$Pin = (Get-Content -Raw "$P.sha256").Trim()
& "$B\host\Release\ay-probe.exe" $P $Pin
& "$B\host\Release\ay-demo.exe" $P $Pin ginny-example
& "$B\host\Release\ay-midi.exe" $P $Pin ginny-example.mid ginny-example.aypreset ginny-example.wav
```

`ay-demo` writes two editable files. **Split Cartridge** is an original
150 BPM, 4/4 cue: 317 notes across five Nessie channels or 420 across ten
Ginny channels. Each version uses a single chip package; no additional
voices or mastering. The expected length with release tail is 638,400
stereo frames at 48 kHz. The probe checks two identical attacks with an
intervening state load and silence after reset.

`ay-song` instead reads this prototype's v1/v2 `.ayaori` project, replacing
exactly one track with the selected **one-based** chip lane and patch ID.
The remaining tracks still use the prototype engine. Gain, mute and tempo
remain in the host. The included v1 fixture has 768,000 frames. A render
does not modify the project or install a device in the main editor.

## Playing and editing

1. Open `ay-studio`. Choose a hardware channel at the top. The cartridge
   slot lists only the patches for that channel. Changing it auditions the
   actual module. On Ginny, FM 6 and the DAC share one button.
2. Drag a dial vertically (Shift for fine), or focus it and use arrows.
   The red Play key / Space previews a riff. Stop / Escape stops it. Focus
   the piano to play `A W S E D F T G Y H U J K`; arrows shift octaves.
   These are short one-shot auditions, not a held live MIDI input.
3. **Steps** restarts on each note. Click a numbered header to change length.
   Drag cells, double-click for exact entry or use arrows and ±. Backspace
   or right click resets. Row 1 changes pitch in semitones on pitched voices;
   noise/sample controls use hardware index shifts where specified by the
   device. Level is 0–15. A dot means inherit the panel's duty/feedback.
   Loop start is one-based; 0 holds the last step. Speed is in steps/second.
4. Save the **entire instrument** with File → Save preset. This includes
   every channel and the sample bank, not a playing cursor. Opening a preset
   labels the cartridge **User patch**. A failed load preserves the edit;
   undo/redo holds up to 64 transactions and one drag is one transaction.
   **Save new** writes a named `.aypreset` beside the loaded package, e.g.
   `Nessie.ayplug.data/org.ayaori.nessie/Presets/`. Move this folder with
   the package. For a read-only parent or C:, explicitly choose another
   writable local data folder on a non-C: drive; it applies to this editor
   session only. Opening older files does not relocate them. See the
   [storage contract](../portable/README.md).
5. For the demo above, File → Open preset → `split.aypreset`, then
   File → Preview multichannel MIDI or Render MIDI to WAV → `split.mid`.
   File → Render riff also works without a sound card. Playback starts
   from a prepared snapshot: audition again after editing. Live monitoring
   requires a 48 kHz stereo Int16 output; no latency guarantee is made.

### MIDI limits

MIDI channels 1…5 or 1…10 map directly to the hardware buttons, regardless
of MIDI track order. One voice per button. The newest note takes over;
late Offs use FIFO matching so they cannot cut off a replacement. A pitched
channel accepts ±2-semitone wheel bends. Hold pedal (CC64) defers release;
CC120/123 release the lane using its hardware envelope. There is no GM bank:
program changes, other CCs, pressure and SysEx are skipped, not dispatched.
Unsupported note channels reject the import instead of silently losing music.
The console reports steals and ignored messages. Format 0/1 PPQ only, tempo
changes supported, 2 MiB / 64 tracks / 200k events / 5 minutes maximum.
See [SMF](https://midi.org/standard-midi-files) and the
[MIDI 1.0 summary](https://midi.org/summary-of-midi-1-0-messages).

## Integration boundary

`ay::Module` owns the library; keep it alive longer than panels and instances.
`AyPanel` is an optional UI-thread widget, not a plug-in-side Qt dependency.
Take `state()` on the control thread, prepare `ay::NativeSource` with an
`ay::Score` and that snapshot off-thread, then render up to 256 frames per
block. At a loop boundary call `restart()` and supply frame-zero values for
all automated lanes. There is no automatic project-schema change, latency
compensation, DAW hot reload, dynamic code delivery or VST bridge here.

Linux x86-64 is the exercised desktop target. CMake also packages Windows
x86-64, Linux arm64 and Android arm64. Each needs its own build and matching
host. For Android, configure each plug-in separately with the NDK toolchain,
`-DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_static`
and `-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON`, then build `Nessie_bundle`
or `Ginny_bundle`. An Android ELF alone is not an APK or proof of app sandbox
loading. A shipping app should package known modules at build time.

The optional experiment has no external runtime downloads. This SDK, host,
demo score generator and original artwork remain GPL-3.0-only. The separate
Nessie and Ginny instrument code is AGPL-3.0-only. See each instrument's
license map and [the combination notes](RESEARCH.md#licensing-boundary).
Ship complete matching sources, scripts, notices and Ginny's LGPL-covered
Nuked OPN2 material including RELINK.md with any binary release.
No claim of bit-identical analogue console output is made.
