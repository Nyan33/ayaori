# Studio controls

- **Ctrl+B**: show or hide the browser. Search in the current folder, star
  locations, preview a WAV, drop it on a track or use the plus button.
  A project embeds short samples. See [format and limits](../desktop/FORMAT.md).
- In **Edit → Preferences → Library**, add plug-in and sample folders. In
  **Plug-ins**, search for Kinu and press Enter. The same browser is in
  **F9 → Instrument → + Instrument** and **Add FX**. Dim external entries
  are inventory only; scanning never loads native code.
- **VST3 worker builds only:** [configure the external worker](../experiments/vst3-host/README.md)
  and select a trusted local instrument via **Project → Attach / relink VST3
  instrument**. Press **Ctrl+K** or the small keyboard beside Ghost in the
  piano roll. Play **A W S E D F T G Y H U J K** (C4 to C5), **Z/X** for
  octaves, or drag on the piano keys. **Esc** disarms, **Stop** disarms and
  rewinds. This is a dry monitor, not recording. It leaves clip playback
  and WAV export on their cached instrument and insert paths.
- [Kinu](../desktop/LIBRARY.md) has two independent wavetable/sample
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
  or remove. The [rack guide](../src/devices/README.md#effect-slots) describes
  the six effects, the instrument and playback limits.
- **File → Export audio or MIDI** (**Ctrl+Shift+R**) renders an arrangement,
  a placement's time span, or an inclusive range of bars. See
  [interchange and stem routing](../desktop/EXPORT.md).

## Reproduce the screenshots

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
Android and vendor editor windows are not part of this desktop experiment. See [interaction references](../desktop/INTERACTION.md) and
[the original app icon](../branding/README.md).
