# Studio controls

- **New project** opens the empty arrangement without instruments, a
  song or a second editor. Choose an installed instrument from **Add →
  Add Plug-in…** (**Ctrl+Shift+T**) or double-click a WAV in **Files**,
  then double-click a pattern slot to start. **File → Open demo** loads
  a separate example. The [playlist guide](../desktop/PLAYLIST.md) covers
  creating and renaming tracks, the loop brace and inline automation.

- **Ctrl+B**: show or hide the browser. Search in the current folder, star
  locations and preview a WAV. The plus button adds a new sampler track.
  Open **Project** to reuse audio, linked patterns and automation.
  Right-click → **Select Unused** selects unused sources in that category;
  it does not delete them. **Duplicate Pattern** makes an independent
  variation. Place it on an instrument before opening Piano Roll.
- **Ctrl+S**: choose a name and a parent for the first save. To collect
  media or change the 30-minute backup setting, open **Project → Project
  settings…**. See [project folders, sharing and relinking](PROJECTS.md).
- In **Options** use **Plug-in folders** and **Sample folders**
  to add search roots. **Theme** previews a finish and accent. In
  **Plug-ins**, search for an [installed instrument](../README.md#external-instruments)
  by name and press Enter to add a track. **Replace · [name]** changes
  a selected channel. **Samples** handles WAV and SF2 separately.
  Unavailable entries are inventory only; scanning never loads native code.
- **VST3 worker builds only:** [configure the external worker](../experiments/vst3-host/README.md)
  and choose a trusted local instrument via **Ctrl+Shift+T**. Use
  **Project → VST3** to relink its binary or edit its parameters. Press **Ctrl+K** or the small keyboard beside Ghost in the
  piano roll. Play **A W S E D F T G Y H U J K** (C4 to C5), **Z/X** for
  octaves, or drag on the piano keys. **Esc** disarms, **Stop** disarms and
  rewinds. This is a dry monitor, not recording. It leaves clip playback
  and WAV export on their cached instrument and insert paths.
- [Kinu in existing projects](../desktop/LIBRARY.md#existing-kinu-projects) has two independent wavetable/sample
  oscillators. Drop a WAV onto A or B. **Matrix** routes macros, key,
  velocity, an envelope or LFO. **FX** adds inserts inside the patch,
  separate from F9. The separate **AyaoriStudio-Kinu-proof** artifact
  includes `proof-kinu/Kinu-Hybrid.ayaori` and `proof-kinu/Nacre.kinu`. Classic table-only projects
  still write schema 7; hybrid settings or macro lanes require 8.
  Save copies when using older versions.
- Double-click a pattern or use **F7** for the piano roll. The header
  names the track and linked passage. With **B**, click to add and hear,
  drag to move, drag the edge for length, or right-click to erase. **V**
  selects without adding or erasing. **E** erases. Double-click a note for
  its properties, including musical length and exact ticks. Hold **Alt**
  for free timing. Ctrl-drag empty space to select, or Ctrl-drag selected
  notes to copy them. **Ctrl+D** repeats the selected phrase and selects the
  copy. **Ctrl+Shift+D** copies the entire pattern into the free slot.
  The scale selector changes the guide; pitch snap affects new pitches only
  while enabled. **Chromatic** disables both. **↑/↓** step one scale degree
  with snap on. A timing edit leaves an accidental intact. For fixed sharps
  or flats choose **Note names** on the Editing page of Preferences. The
  spelling does not change note numbers or the key.
- Open the **⌄** corner menu in either editor. Zoom in time independently
  of track height (Arrangement) or note height (Piano Roll). The piano
  menu also switches the bottom lane between **Velocity**, **Pan** and
  **Fine pitch** where supported. Choose **Large lane** for more room.
  Drag a handle, or Shift-drag for one percent or cent per pixel. Click
  the lane title to fold or reopen it.
- In Arrangement, pulling the right edge back out first reveals hidden
  notes, then repeats the source. **Shift+drag** instead repeats the
  visible portion of a right-trimmed pattern; it moves the source end
  without deleting the tail. **Ctrl+D** makes an independent copy of the
  pattern immediately after the placement if the other slot is free.
- Hold the **middle mouse button** and drag in Arrangement or Piano Roll
  to move in time and vertically. Escape cancels the gesture. **Ctrl+G**
  goes to a song bar; **Ctrl+0** fits the song or open source. Piano Roll
  supports C0–B7 (MIDI 12–107). Writing past the end of a plain phrase
  grows it without changing the project's loop. In Arrangement
  drag a pattern to move it, Shift+wheel to pan, Ctrl+wheel to zoom under
  the pointer. Right-click a pattern to move or repeat it by bar number.
  Populated patterns and automation determine the end of new songs; the
  loop range and source lengths remain independent. See
  [arranging a longer song](../desktop/PLAYLIST.md#arrange-a-longer-song).
- **Project settings** changes the minimum duration and initial meter. Right-click the arrangement
  ruler for a marker. Click or drag to seek. **Ctrl+drag** to set a loop; drag
  its edges to trim, or double-click the ruler to reset. **F8** returns
  to the arrangement and locates automation. Double-click a curve there
  for detailed point values.
- **Options → Editing → Larger controls for touch** keeps one editor in view,
  gives toolbar icons and file rows 44 logical pixels, and folds the menus
  into **⋯** on a narrow screen. Double-tap a clip to edit; swipe the piano
  keys to scroll or pinch in the grid to change the pitch range. A second
  finger cancels the draft note. This is a desktop tablet layout, not an APK.
- **File → Export audio or MIDI** (**Ctrl+Shift+R**) renders an arrangement,
  a placement's time span, a selected loop, or an inclusive range of bars. See
  [interchange and stem routing](../desktop/EXPORT.md).

## Mixer

**F9** opens the mixer. On the editor canvas, **Tab** switches between the
mixer and the editor; in a dialog or form, Tab still moves focus. Master
stays at the left. Select a channel to see its insert list. Double-click a
track name or right-click and choose **Open instrument…** to return to its
instrument editor when available.

### Send a vocal and an instrumental to the same pre-master

1. Choose **+ Bus**, name the bus *Pre-master* and leave its output on
   Master. Right-click its header and choose **Pin next to Master** if
   you'd like it to stay in view.
2. Select the vocal channel. Right-click the destination socket beneath
   *Pre-master* and choose **Route to this bus only**. Repeat for the
   instrumental. This replaces the direct route to Master, so the mix
   isn't fed to Master twice.
3. Put shared processing on *Pre-master* and set the balance there. Keep
   final processing, for example a limiter, on Master.

### Add an effect

- Use **Mixer tools…** for Studio's internal processors. Each audio bus
  accepts up to 16 independent internal slots. Click the **effect name**
  or press **Enter** on a filled slot to open its own editor window. Click
  again to bring it to the front. Bypass and Mix belong to that instance;
  multiple copies can use different settings. The
  [rack guide](../src/devices/README.md#effect-slots) describes the chain.
- Use **+ Plug-in…** to choose an installed VST3 effect on a supported
  track. This separate slot is not available on Master, group buses,
  MIDI Out or AyPlug instrument tracks. AyPlug effects aren't supported
  yet. [Installing plug-ins](../README.md#external-instruments).
- Drag a fader or balance control, Shift-drag for precision, Escape to
  cancel or double-click to reset. Right-click a channel gain or mute to
  create or edit an automation clip.

## Reproduce the screenshots

`--smoke DIR` checks the empty start, real picker, creation up through
track 16, deletion and reuse, inline editing, loop and save/reopen.
`--smoke-session DIR` starts a four-track project and verifies mixer routing.
`--smoke-timeline DIR` creates a 136-bar song and opens it again. It checks
a distant linked phrase, gain lane, 44.1/48 kHz wraps, range and full-song
WAV/MIDI. In the generated `Long.ayaori`, jump to bar 129 to hear the B
part. This is a navigation fixture; the long gap before B is deliberate.
`--smoke-phrase DIR` checks a seven-press pencil edit, linked passes, safe
selection, an automated second Lead with Delay, project recall, and two loop
wraps against 44.1/48 kHz WAV exports. On Linux, run `desktop_playlist_drop`
through CTest with the Qt minimal platform plug-in for actual drag-and-drop.
`--smoke-icons DIR` covers focus, native cursor shapes, touch and keyboard
at 100%, 125%, 150%, 175% and 200% in separate CTest processes.
`--smoke-scale DIR` verifies scale guidance and snapping, including slides
and Undo. `--smoke-chrome DIR` exercises the compact transport, master
meter and independent insert controls.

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
These checks do not exercise Android or VST3 vendor windows. The [native AyPlug editor check](../desktop/AYPLUG.md) is separate. See [interaction references](../desktop/INTERACTION.md) and
[the original app icon](../branding/README.md).

### Audio usage

**Options → Audio settings** (**Ctrl+,**) selects the output. **Ctrl+B** or the folder key in the right editor group toggles the left browser for the current editor. **DSP** measures the time Studio spends feeding each requested buffer relative to its playback duration. The readout smooths recent work; hover for the peak and count of buffers over their time budget since the last idle interval. An overrun is not a confirmed dropout. A dash means no fresh audio work, not 0% system CPU.
