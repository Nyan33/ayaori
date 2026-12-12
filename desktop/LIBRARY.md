# Instruments and effects in Studio

## First sound

Open **Examples/Kinu-Studio.ayaori** from the Windows test folder, or set
up a sound in your own song:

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
4. Choose **Morph A**, **Morph B**, **Blend** or **Cutoff** in the top
   automation selector, then click the curve icon. Enter key points in
   **F8**. An automated parameter belongs to its clip; its manual control
   stays disabled. Return via **F9 → Instrument → Edit Kinu**. Use **−**
   on the chosen parameter to remove its clip. Bypassing Kinu keeps its
   patch and automation. Remove those clips before replacing the synth.
5. Save a copy and reopen it in this build. **File → Export audio or MIDI**
   renders a stereo WAV using the same instrument and inserts. MIDI exports
   note information, not the synth sound or the patch.

This first Kinu editor is a built-in wavetable instrument, **not** a host
for third-party plug-ins. Choosing WAV here assigns a separate track
sampler. Effects in this build belong to the mixer channel, not the preset.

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
  by name, not validated or launched. AYPLUG package names and roles may
  be read from a bounded descriptor, never by running its code. A listed
  file is neither authorized nor guaranteed to work.

Folders are local preferences, not song data. The scanner follows
subfolders, skipping linked children, junctions and package contents.
Root entries are normalized and deduplicated. Limits: 24 folders per type,
24 levels, 120,000 examined entries and 12,000 results per scan. Choose
more specific folders for large collections. The scan button’s tooltip
reports warnings. WAV/SF2 headers are screened for obvious problems, not
decoded or certified by discovery.
