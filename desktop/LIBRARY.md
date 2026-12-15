# Instruments and effects in Studio

## First sound

Studio starts with an empty arrangement and ships without plug-ins.
A system VST3 scan may show instruments already on your computer.
Use **Add → Add Plug-in…**, **Ctrl+Shift+T** or the **+** above the tracks.
Choose an installed instrument by name, or drag it from **Plug-ins** onto
the empty arrangement. Cancel leaves the song unchanged. **Add → MIDI Out**
is silent routing, not a synth. To play without a plug-in, double-click a
WAV in **Files**, load a WAV or SF2 from **Samples**, or open **File → Open demo**.

[Find compatible plug-ins and install them](https://github.com/Nyan33/ayaori#external-instruments).
The same link is in the empty picker and plug-in folder settings. Following
it opens a browser; Studio does not download the instruments.

## Existing Kinu projects

1. Open a song that already contains Kinu. For a test project, download
   the separate **AyaoriStudio-Kinu-proof** artifact from a successful
   Windows Studio run and open `proof-kinu/Kinu-Hybrid.ayaori`. It is not
   part of the application ZIP. In the mixer, double-click the track name
   or right-click it and choose **Open instrument…**.
2. Choose a preset with the arrows or pull-down. Try *Copper bass* and
   *Paper bells* on different tracks. Click or slide across the keyboard
   to preview a note. With the keys focused, use ←/→ and Space.
3. Drag an oscillator’s Morph control, tune the two oscillators apart and
   blend them. Spread changes the stereo distribution. Level trims the
   instrument, not the mixer fader. Set the amplitude envelope, spectral
   low-pass shape and its envelope movement. The LFO animates the sound.
   Dragging is a single edit; right-click for a number, Ctrl for fine
   adjustment and Alt to reset a dial. Undo and Redo follow the song.
4. Choose **Morph A**, **Morph B**, **Blend**, **Cutoff** or a macro in the top
   automation selector, then click the curve icon. The automation clip
   appears on the playlist. Double-click it to fine-tune its points.
   An automated parameter belongs to its clip; its manual control
   stays disabled. Return via **F9** and the track name. Use **−**
   on the chosen parameter to remove its clip. Bypassing Kinu keeps its
   patch and automation. Remove those clips before replacing the synth.
5. Save a copy and reopen it in this build. **File → Export audio or MIDI**
   renders a stereo WAV using the same instrument and inserts. MIDI exports
   note information, not the synth sound or the patch.

## Save a reusable Kinu sound

In **Edit Kinu**, the save icon writes a new `.kinu` sound with its
audio. The default is `Ayaori.data/Plugins/org.ayaori.kinu/Presets/` next
to the Studio executable, not your song or current working directory.
Check **Save in**, enter a name and click **Save new**. Existing sounds
are never replaced. On C: or a read-only installation, choose **Choose
another data folder** and select a writable local folder on another
drive. This choice lasts for this editor session only.

The folder icon opens both new and older `.kinu` files in place. Opening
a sound does not copy it or change the save destination. For a portable
installation, move `Ayaori.data` with Studio. **File → Save** still saves
the song itself, including its current instrument state.

## Turn a WAV into an instrument

Use Kinu's **Sound** tab. Drag a WAV from **Files**, a WAV result in
**Samples**, or your system file manager onto oscillator A. Alternatively
click A's folder button. Dropping on a track instead loads the track
sampler, which is **not** an oscillator. You can leave B as a wavetable,
load a second recording or turn its Level down to hear A on its own.

- The root key is read from a final note in the filename, e.g.
  `Rhodes_D#4.wav`, or defaults to C4 (MIDI 60). There is no pitch
  detector. Choose the root, turn on the keyboard icon, and set Tune
  and Fine to zero for the original pitch at the root key. Disable
  tracking for fixed-pitch hits. Tracking follows slides too.
- Drag the white flags to trim. Turn on the loop button. Set the two
  amber flags **inside** the white pair to keep a transient out of the
  repeat. The crossfade control is limited to half the loop. Switch
  back to **Wavetable** to keep the recording but not play it. The
  oscillator's × forgets its audio without deleting the original.
- Use mono or stereo RIFF WAV: PCM 8, 16, 24 or 32 bit or float32 at
  8–192 kHz, up to 16 MiB, 30 seconds and 2,880,000 channel samples,
  whichever limit comes first. For example, stereo 96 kHz fits 15 s.
  This is transposition by playback speed, not independent time stretch.

### Make the sound move

On **Matrix**, set the first row to **Macro 1 → Start A**, depth +50%.
Turn the first macro and play a fresh note. Start is sampled at note-on,
so holding one key does not scrub the audio. Assign **Macro 1 → Pan B**
in another row to hear an immediate change as well. Choose **Macro 1**
in the automation selector, click the curve icon and double-click the
new clip in the playlist. The macro reads the clip instead of its dial.

Eight rows can map four macros, LFO, Amplitude, Velocity and Key. Depth
is signed. Start accepts only macro, velocity and key. Destinations
include Blend, Cutoff and each source's Level, Pan, Morph or Start.
The selected oscillator mode determines which destinations apply.

### Keep the effects with the sound

In **FX**, choose an effect and press **+**. Use up/down or drag rows to
change order. The checkbox bypasses one insert. Its Mix blends the
output with what **entered that slot**. The display measures a reference
pluck through the selected slot, not the live channel or whole chain.
The patch has eight serial slots; Saturator, Chorus, Equalizer, Delay,
Reverb and Compressor can repeat. The track's F9 chain is downstream
and independent.

Use the disk button **beside the Sound / Matrix / FX tabs** to save a
`.kinu` patch. The adjacent folder loads a patch such as
`proof-kinu/Nacre.kinu` from the separate proof archive. Both samples, region markers, the matrix,
manual macro values, instrument level and internal FX travel with it.
Song automation, MIDI notes and F9 effects stay with the project.
The newer features require project schema 8; make a copy for older builds.
These controls edit the old project’s embedded instrument, not a new external plug-in.

## Find sounds on disk

Open **Options → Plug-in folders** or **Options → Sample folders**, or click the gear in the picker.
Choose **Plug-ins** or **Samples**, press **Add folder…**, or paste an
absolute directory path and press **Add**. Choose **Apply and rescan**.
The circular arrow in the browser repeats discovery. **Remove** forgets
a folder without deleting any files. **Cancel** discards your edits.

- **Files** provides a tree, WAV preview and your sample locations.
  **Samples** searches configured WAV/SF2 folders. **Plug-ins** searches
  installed plug-ins by name only, ignoring case. The Add picker accepts
  instruments and the effect picker accepts effects; neither includes
  presets, sample files, internal tools or unclassified bundles. Press ↓ from
  search and ↑ from the first row to go back. In the sidebar **Enter**,
  **Ctrl+Enter**, double-click and **Add track** all create a new instrument
  track for a selected sound. They never replace a track just because it
  is selected in the arrangement. Use **Replace · [track name]** explicitly
  or drop onto the intended track and confirm. In **Files**, double-click
  a decoded WAV or press **+** to add it on a new sampler track. Right-click
  the empty pattern for **Place WAV at original pitch**. To control a vocal
  from a second track, see [MIDI Out and Neptunia](NEPTUNIA.md).
- In a picker opened from a specific channel or FX slot, **Enter** uses
  that named destination. Check the destination before confirming. Space
  and Delete edit search text; Enter while scanning or without a selected
  result does not load a sound.
- SF2 files are indexed in either folder type, WAV only in sample
  folders. Decoding starts only after selection or explicit file preview.
  A failed load does not replace your sound. Undo reverses a sound change.
- **Mixer tools…** adds Studio’s internal processors separately from
  external plug-ins. Each audio mixer bus, including
  Master, accepts up to 16 native inserts. Insert and Replace operate
  within that chain. Click a filled slot’s name (or press **Enter** on it)
  to open or focus its own editor. Other instances can stay open. Drag
  the name to reorder; power and Mix work without opening a window.
  The external VST3 slot described below is separate: its host controls
  do not open a vendor GUI.

### Load a VST3

1. **Preferences → Plug-ins → Scan standard VST3 folders** includes the
   usual user and system locations; hover over it to see the paths. Add
   a custom location if needed. Choose the containing folder, not a DLL
   inside the bundle.
2. Choose **+** for a new track, **Replace instrument** on a track header,
   or **+ Plug-in…** on a supported mixer channel. The
   **VST3** button limits the results to that format without replacing
   the category filter. Check the name and destination, then press
   **Enter**. For a legacy bundle with no declared type, choose
   **Unclassified VST3…** in the appropriate instrument or effect picker.
   The worker checks the requested role only after explicit approval.
3. Review the local path in the confirmation. Only load a plug-in you
   trust. A [separate worker](../experiments/vst3-host/README.md) runs
   native code; it is **not a sandbox**. Cancelling leaves the project
   untouched. A new instrument track is committed only after the worker
   binds and renders it.
4. Approval is local to this session. On a new launch, select the track
   and use **Relink VST3 instrument** or **Relink VST3 effect** in the
   left **Plug-ins** browser. **Project → VST3 → Attach / relink** also works.
   Confirm the same plug-in to recover its saved state. Selecting a
   different sound through the normal picker replaces the patch instead.

The current worker supports plain MIDI notes, arrangements up to 30 seconds
and one stereo VST3 insert per supported track, before its native chain.
Master, group buses, MIDI Out and AyPlug instrument tracks don't accept
VST3 inserts. **Project → VST3** has effect Mix and Bypass controls.
A non-worker build can show installed plug-ins but not load them.

**Unavailable** lists incompatible or inventory-only entries. Hover over
a row for the reason. Scans examine VST3 bundle headers and bounded class
metadata without executing plug-in code. CLAP, LV2, AU, VST, AAX and DLL
entries are inventory only. Compatible [ABI 2 MIDI instruments](AYPLUG.md)
use a bounded descriptor, a separate local trust decision and optional
editor approval. A listed plug-in is not guaranteed to work.

### Other preferences

**Audio** selects the stereo output, requested buffer and note preview.
The playback engine runs at 48 kHz; the duration shown is a buffer request,
not measured device latency. **Editing** sets new-project tempo, snap,
velocity, ghost notes and touch sizing. **Theme** previews the same six finishes as the first-run guide:
Classic, Midnight Navy and Blackout are dark; Sakura Milk, Silver Desk
and Warm Ivory are light. Set the accent separately or leave it on
**Automatic**. **Cancel** restores the previous finish and accent.
**Reset page** resets only the current page. Existing Graphite and
Midnight settings keep their saved IDs. A profile still using the older
Olive finish can keep it; it isn't a seventh first-run choice.

Folders are local preferences, not song data. The scanner follows
subfolders, skipping linked children, junctions and package contents.
Root entries are normalized and deduplicated. Limits: 24 folders per type,
24 levels, 120,000 examined entries and 12,000 results per scan. Choose
more specific folders for large collections. The scan button’s tooltip
reports warnings. WAV/SF2 headers are screened for obvious problems, not
decoded or certified by discovery.
