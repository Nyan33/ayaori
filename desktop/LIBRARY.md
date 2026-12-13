# Instruments and effects in Studio

## First sound

Open **Examples/Kinu-Hybrid.ayaori** from the Windows test folder, press
Play and open **F9 → Lead → Instrument → Edit Kinu**. The project already
contains both oscillator recordings. For a table-only example use
**Examples/Kinu-Studio.ayaori**. To start from an empty track:

1. Select the track in the arrangement, press **Ctrl+B** if the browser is
   hidden and select **Plug-ins**. Search for **Kinu**, then press Enter.
   The orange button names the destination. In the mixer (**F9**) use
   the channel name, then **Instrument → + Instrument**.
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
   automation selector, then click the curve icon. Enter key points in
   **F8**. An automated parameter belongs to its clip; its manual control
   stays disabled. Return via **F9 → Instrument → Edit Kinu**. Use **−**
   on the chosen parameter to remove its clip. Bypassing Kinu keeps its
   patch and automation. Remove those clips before replacing the synth.
5. Save a copy and reopen it in this build. **File → Export audio or MIDI**
   renders a stereo WAV using the same instrument and inserts. MIDI exports
   note information, not the synth sound or the patch.

## Turn a WAV into an instrument

Use Kinu's **Sound** tab. Drag a WAV from **Files**, a WAV result in
**Plug-ins**, or your system file manager onto oscillator A. Alternatively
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
in the automation selector, click the curve icon and draw points in
**F8**. An automated macro reads the clip instead of its manual dial.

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
**Examples/Nacre.kinu**. Both samples, region markers, the matrix,
manual macro values, instrument level and internal FX travel with it.
Song automation, MIDI notes and F9 effects stay with the project.
The newer features require project schema 8; make a copy for older builds.
This is a built-in instrument, not an external plug-in host.

## Find sounds on disk

Use **Edit → Preferences → Library** (**Ctrl+,**) or the gear next to the
search filter. Select **Plug-in folders** or **Sample folders**. Use
**Browse…** or paste an absolute path and press **Add**. Choose **Apply
and rescan**. Remove only forgets that folder; it never deletes files.
Cancel discards edits. The circular arrow in the browser repeats discovery.

- **Files** is the file tree with WAV preview and your sample locations.
  **Plug-ins** combines built-ins, discovered sounds and inventory.
  Search terms match name, category and details, ignoring case. Press ↓
  from search or ↑ from the first row to switch focus. Confirm a selection
  with Enter, double-click or the action button.
- **Add FX** uses this same list and appends an independent effect. Each
  mixer bus accepts up to 16. The slot menu also supports Insert and Replace.
  The Master can receive effects, not instruments.
- Load an SF2 bank, the built-in **Thread Studies** bank, or a supported
  short WAV. SF2 is indexed in either source type, WAV only in sample
  folders. Decoding takes place only after explicit selection or file
  preview. A failed load does not replace your sound. **Track source**
  restores the track’s native generator. Undo can reverse these edits.
- **Unavailable** shows unsupported formats and inventory. Hover for the
  explanation. VST3, CLAP, LV2, AU, VST, AAX and DLL entries are detected
  by name, not validated or launched during scanning. In a
  [worker-enabled build](../experiments/vst3-host/README.md), use the
  explicit VST3 attach command to load a trusted local module.
  AYPLUG package names and roles may
  be read from a bounded descriptor, never by running its code. A listed
  file is neither authorized nor guaranteed to work.

Folders are local preferences, not song data. The scanner follows
subfolders, skipping linked children, junctions and package contents.
Root entries are normalized and deduplicated. Limits: 24 folders per type,
24 levels, 120,000 examined entries and 12,000 results per scan. Choose
more specific folders for large collections. The scan button’s tooltip
reports warnings. WAV/SF2 headers are screened for obvious problems, not
decoded or certified by discovery.
