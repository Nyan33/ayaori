# Playlist quick start

**File → New project** (`Ctrl+N`) opens an empty arrangement. To explore a
pre-filled session instead, choose **File → Open demo**.

1. Choose **Add → Add Plug-in…** or click **+** above the track headers
   (`Ctrl+Shift+T`). Choose an [installed instrument](../README.md#external-instruments),
   then **Add instrument track**. Cancel leaves the project unchanged.
   With no plug-ins installed, double-click a WAV in **Files** instead.
2. Double-click the track grid to open the corresponding pattern in the
   piano roll. The header shows the track, bars and, where applicable, the
   linked pass. One edit changes all linked repeats. See below for the
   pencil controls. Press `F7` to return. Drag the pattern's right edge to
   reveal any trimmed notes, then repeat the source. **Shift+drag** the
   trimmed edge to repeat only the visible part instead. `Ctrl+D` in Arrangement (`Ctrl+Shift+D` in Piano Roll) puts an independent copy of the
   source after it, only if the other slot is free. Trimming a placement
   does not overwrite its source length.
3. Click or drag the ruler to move the playhead. **Ctrl+drag** the ruler
   in either direction to set and enable a loop. Move the short brace
   above the ruler or drag its ends. Double-click to clear the loop range.
   The transport loop button toggles playback repetition without clearing
   the selection. This is separate from the pattern's own repeat length.

## Select and move clips

Drag a box from empty space or **Ctrl+drag** over existing clips.
The Select tool in the upper-left corner also starts a box on a clip.
**Shift+drag** adds to the selection. **Ctrl+click** or **Shift+click**
toggles an individual clip. **Ctrl+A** selects arrangement clips while
the timeline has focus. Automation points stay in their own lanes.

Drag a selected body, not its edge, to move the group. Drop audio on
audio tracks and patterns on instrument tracks with a free slot.
A forbidden pointer means the group will not fit; no clip is moved.
**Esc** cancels the gesture, **Ctrl+Z** undoes a move, and **Delete**
removes the placements, retaining the sources in the project browser.

## Edit recorded audio

- Drag a local WAV from **Files**, **Samples** or the system file manager
  onto empty Arrangement space. **Add → Audio clip…** starts the clip at
  the cursor instead. Drag its waveform block to move it. Double-click
  the block to open its settings.
- Drag the trim markers on the waveform or type **Start** and **End**.
  **Replace…** swaps the recording and resets the cut without changing the
  placement, timing settings, routing or effects. **Plays** includes the
  first pass. **Apply** commits one undoable edit; **Cancel** leaves the
  arrangement unchanged. The preview buttons audition the draft dry.
- **Stretch** is the default. **Original** keeps the recorded duration
  and the original pitch unless you change **Pitch**. **Source BPM** uses a
  tempo you enter for the cut; there is no automatic tempo detection.
  **Beats** follows project tempo, including changes. **Seconds** fixes
  length even if the tempo moves. **Resample** couples speed and pitch:
  use **Original** to set pitch directly, or a fit to set length.
- **Vocal** applies independent formant shaping to a monophonic voice.
  Setting **Formant** to 0 st aims to retain the vowel colour when pitching
  up or down. This is an envelope estimate, not pitch correction, vocal
  separation, or a guarantee for a noisy/multivoice recording.
- **Create sampler → Selection** or **Full WAV** creates a new MIDI
  instrument track and opens its Piano Roll. It shares the original
  recording without duplicating PCM. Clip pitch, formant, timing and
  repeats are not applied to the sampler.

The project embeds WAV audio as PCM16, so it reopens without the imported
file. One source is limited to 16 MiB of WAV data on disk, 30 seconds and
2.88 million channel samples, whichever comes first. Supported input is
mono or stereo uncompressed PCM (8/16/24/32-bit) or float32 at 8–192 kHz.
An audio track routes all its clips through the same fader and effects.
Drop another WAV on the **timeline** of that track to add a placement,
or right-click and choose **Add audio clip here…**. Dropping on a
header is not an implicit request to overwrite a recording. Use **Replace…**
to change the selected source. Right-click for **Duplicate audio clip**,
**Remove audio clip** (when there are several) and **Other audio clips**
when one hides another.

## Fades and crossfades

1. Drag the **triangles** in a clip title sideways to fade in or out.
   Timing snaps to the Arrangement grid. Hold **Alt** for free timing.
   For precise entry, right-click the clip and pick **Fade in** or
   **Fade out → Set length…**. The orange handles mark manual lengths.
2. Drag the **circles** vertically to bend a curve. Use **Smooth
   (S-curve)** for gentler endpoints, or **Linear** for a straight line.
   Alt-click a circle to reset its bend. The waveform follows the envelope
   even when controls are hidden.
3. Enable **Project → Auto crossfade** (also in the Arrangement corner
   menu). It starts off. Overlap two clips on the same row: the first fades
   out while the second fades in across their overlap. Drag either to
   resize the transition. A shorter insert entirely inside a longer
   recording fades up and back down, revealing the original again.
   On a matched pair, drag a circle up to move the crossing later, down
   for earlier. **Shift** changes both levels. **Ctrl** separates the two
   curves; **Linear** restores a matched pair.
4. A hand-set edge, even a **Hard cut**, survives moves and toggling the
   project mode. **Follow project** or Alt-click the triangle to hand it
   back. Switching Auto crossfade off removes only automatic transitions;
   one Undo restores them. **Show fade controls** (**Shift+F**) changes
   the view only. Escape cancels a drag; one Undo reverses a whole gesture.

Fades surround the complete placement including its repeats. Trimming
or stretching clamps the audible edge to the available audio without
forgetting the requested time. The clip editor auditions manual fades
without neighbouring clips. Listen in the Arrangement to hear the blend.
A project holds up to 256 audio placements and up to 16 sounding at
once per track, subject to the project media and render budgets.

## Click and follow

The last two keys in the playback bank are independent. Both start off.

- **Metronome** plays a soft click on each beat and a higher accent on the
  first beat of each bar. It follows tempo curves, signature changes and loop
  boundaries. The click goes to the listening output, not through the mixer
  or into exported files. There is no count-in.
- **Follow playhead** scrolls the arrangement and the open piano roll during
  playback. Once the playhead reaches two fifths of the view, the remaining
  three fifths show what comes next. A loop can carry the view back to its
  start. The piano roll follows only the passage you opened. Dragging a note,
  a clip or the scrollbar takes priority. Switch Follow off to browse freely:
  playback, zoom, selected notes and the loop remain where you left them.

## Arrange a longer song

Eight bars at 4/4 are the **initial viewport**, not the end of the project.
The song grows to the end of the last populated pattern or automation clip.
**Project → Project settings → Minimum length** can reserve extra silence.
Set it to **Follow last clip** to shrink again after the last clip is moved
or deleted. An empty arrangement shows the original eight-bar workspace.
Previous projects retain their original duration as a minimum until you
opt into following the last clip. Save a copy before opening in a new build.

- **Ctrl+G** (**View → Go to bar…**) jumps to a bar, even in empty space.
  Hold the **middle mouse button** and drag the sheet in either direction
  across time and tracks; **Esc** restores the starting view. The gesture
  also works on the ruler and over a clip. **Shift+wheel**, a horizontal
  wheel or the bottom scrollbar pans in time.
  **Ctrl+wheel** zooms around the pointer; **Ctrl+0** fits the song and loop.
  Go to bar restores an editable scale after a large overview.
- Drag a pattern's body to move it. Its right edge changes its arranged
  length, repeating the source rather than stretching the notes. Drag
  near either side of the viewport to continue across its edge. Escape
  cancels. Right-click a filled pattern to move, extend or loop it.
  The repeat commands show the period and ask for an inclusive end bar.
- For a one-bar beat in a four-bar source, trim the right edge to bar 2.
  Dragging back to bar 5 reveals the other three bars, even if silent.
  **Shift+drag** to bar 5 or choose **Repeat visible A (1 bar) through
  bar…** and enter **4** to play four linked passes instead. This changes
  the piano-roll repeat marker, not the notes. Undo or move the marker
  back on the piano ruler to restore the full source. The visible command
  requires a right-trimmed source with no part hidden behind another clip.
- For example: create A, repeat through bar 32, jump to 129 and double-click
  empty space on that track to start B. Add notes. A stays where it was.
  A and B have independent locations, but editing a linked pass changes
  every repeat of that same source. The original A-over-B layout preserves
  its historical priority; independently moved patterns cannot overlap.
- The playback loop can be somewhere else entirely. Neither a loop nor
  looking at an empty bar pads a normal export. Use **File → Export audio
  or MIDI** and choose **Entire arrangement**, **Span of …**, **Loop region**
  or **Custom bars** (both ends inclusive). To export just bars 129 and
  130 at 120 BPM in 4/4, set the two bar numbers to 129 and 130: 4 seconds.
- The experimental external VST3 stem renderer is still limited to **30
  seconds of song time**, including on programs with a shorter selected
  range. Built-in instruments and effects do not have this restriction.
  Extending a song invalidates stale external stems, not the saved plug-in
  binding. Undoing the extension can restore the rendered sound.

## Route and replace instruments

Right-click a track header to replace, rename or remove it. Removing a
track removes its inserts but keeps its curves marked **Missing**.
Automation for a different track that was merely placed here returns to
its owner. `Ctrl+Z` restores the edit. Select a channel in the mixer to
return to its track, or select a track to inspect its inserts in the
mixer. Master never owns MIDI notes.

In the **Plug-ins** sidebar, **Enter** and double-click add the highlighted
sound to a new track. **Replace · Bass**, for example, acts only on Bass.
Drop a sound below the last track to add one. Dropping on an existing
instrument asks before switching its source. Its notes, name and effects
stay in place. Dropping onto an automation lane does nothing.

## Write and edit notes

- The piano roll normally fills the editor. Choose **View → Show arrangement
  above piano roll** to keep both panes open in this session. Drag the divider
  to resize them. As you erase, every visible pass of the edited pattern
  updates immediately. **Esc** restores the whole stroke; releasing the mouse
  commits one edit for **Ctrl+Z**. **F6** still returns to the arrangement.
- **C0–B7** is eight octaves (MIDI 12–107, middle C = C4). The lowest
  six keys C0–F0 place ordinary notes. Wheel vertically for pitch, or
  **middle-drag** to pan both axes, even with the eraser active. Press
  **Esc** during a pan to restore the starting view.
- Use **Shift+wheel**, the horizontal scrollbar or **PgUp/PgDn** for
  time, **Ctrl+wheel** for zoom, **Ctrl+0** to fit the source. **Ctrl+G**
  jumps to a song bar without seeking audio. A fresh phrase starts at
  16 quarter notes, not a writing limit. For example, on an empty track,
  enter one note at bar 1, use **Ctrl+G → 33** and add another: a single
  undo removes that second note and restores the previous bounds.
- Scrolling alone never extends a pattern. Placing or moving a note past
  an untrimmed, unrepeated source grows it to the next bar boundary where
  possible. A neighbouring occupied pattern, a trim or a linked repeat
  takes precedence. Move the neighbour or adjust the edges first.
- The pencil (`B`) auditions new notes. Drag a note to move it, drag the
  right edge for duration, or right-click to erase. Hold Ctrl or Shift
  while dragging to copy. Click a note to reuse its length and velocity
  independently of the timing grid. Press Escape to cancel a drag.
- Use the arrow (`V`) to select without adding notes on empty space or
  erasing on right-click. Delete removes a selection. The eraser (`E`)
  works without a secondary mouse button. **Ctrl+click** toggles a note.
  **Ctrl+drag** empty space to select a group in Draw mode. **Shift+drag**
  from empty space in Select mode adds to the selection.
- Snap covers whole, half, quarter and smaller notes down to 1/128, plus
  the current **Beat** and **Bar**. Choose **None** or hold **Alt** to
  draw, move or resize without the grid. In note properties, choose a
  **Note value** (e.g. 1/2) or enter **Length** in ticks (960 per quarter).
- Toggle **Slide** with the triangle button or **S**. Only instruments
  supporting per-note pitch motion enable it; see [slide notes](INTERACTION.md#per-note-slides-and-colour-groups).
- Double-click a note to edit pitch, duration and velocity. Pan and fine
  pitch appear on instruments that support them. The **Velocity** label
  folds the lower lane. Other tracks' outlined notes are read-only.
- Right-click the piano ruler to set the source repeat length. Double-click
  the repeat marker to switch between one linked pass and the whole source.
  To make an independent variation, use the other slot rather than editing
  a linked pass. A playback loop does not change note or clip lengths.

## Editor view and note expression

- The corner chevron in each editor changes time zoom and row height
  independently. **Fit song** and **Fit source** change the view, not
  the loop, notes or duration. Middle-drag still pans in two dimensions.
- Blanc Forge shows the names of its strikes directly on the Piano Roll keys. Hover a row for its pitch as well (e.g. Kick · C2). For a plain keyboard, clear **Show instrument note names** in the Piano Roll view menu. Melodic instruments keep their usual note names.
- In the Piano Roll view menu, choose **Velocity**, **Pan** or **Fine pitch**.
  Only supported lanes are enabled. Velocity sets the initial note level;
  a slide's optional volume is a separate target, not a second velocity.
  Positive pan is right. Fine pitch is measured in cents (100 per semitone).
  Shift-drag for one cent or one percent per pixel; the centre line is zero.
- **Large lane** expands the lane. Click its title to collapse/restore it.
  Escape cancels the draft; Ctrl+Z reverses one completed drag.
- **Options → Editing → Note names** chooses Automatic (follow the scale),
  Sharps (C♯) or Flats (D♭). This preference changes spelling only.
  It never rewrites the song, MIDI key numbers, scale or snap.

## Colour groups and slides

Pick a number for new notes. Shift-click a colour to also recolour
selected notes. On supported instruments press **S** to draw a silent
slide: it moves only held notes of its colour. **Alt-drag** with the
slide tool still attaches a bend to one selected note. See the
[interaction guide](INTERACTION.md) for chords and expression.

## Automate a parameter

Select time on the ruler and a track, then click the curve icon next to
**+**. Or right-click the track and choose **Create automation
clip**. On the grid, a click outside the selection starts a one-bar clip
at that position, limited by the next clip or the workspace ceiling. The automation
appears directly below the track. `F8` reveals existing automation.

- Drag a clip to move it in time or to another track. Hold it near the top
  or bottom edge to scroll. Moving it vertically changes only where it
  appears, not the sound it controls.
- Drag an edge to scale its timing. Overlaps on the same parameter and
  edits that would merge points are rejected.
- Right-click an empty spot inside the curve to add a point. Drag to edit;
  hold Shift for fine timing. Right-click a point to change its outgoing
  segment or remove an interior point. Drag the diamond between two
  different levels vertically to bend a ramp. Shift gives fine control;
  right-click a bent diamond to reset it. Double-click the clip for a
  larger graph and exact values. Click the graph to add a point, drag
  circles to move or diamonds to bend, and press OK to apply the entire
  clip as one edit. Switches always hold. Delete removes a selected clip.

The initial value applies before the first clip. Each ending value holds
until the next clip starts. For mixer strips, insert slots, instrument
controls and third-party plug-ins, see [automating a control](CONTROL_CAPTURE.md).
You can also automate tempo and Kinu's Morph A/B (wavetable only), Blend,
Cutoff and Macros 1–4.

**Current limits:** 16 instrument tracks; two independent sources per
track, up to 4,096 notes per source; 8,192 quarter notes of address
space (2,048 bars at 4/4). This is a safety ceiling, not a preallocated
duration. Extremely dense arrangements may exceed the scheduling memory
budget. Up to 256 automation clips and
256 points per clip. Loop and clip boundaries snap to sixteenth notes.
See [Project format](FORMAT.md) for backward compatibility.


## Editing a motif in the Piano Roll

- Drag a box from empty space with Select (`V`), in either direction. With
  Draw (`B`), use `Ctrl`-drag on empty grid instead. Hold `Shift` to add
  another box. `Esc` abandons the current box; `Ctrl+A` selects this source.
- `Ctrl+D` repeats the selection immediately after its latest note end.
  The new notes stay selected for consecutive duplicates. Time offsets,
  velocities, pans, tuning and slide data follow the motif. A collision, a
  shortened source or an occupied next phrase blocks the whole operation.
- Drag a selected note to move the group. `Ctrl`-drag a note to copy
  instead, or use Copy / Cut / Paste at the playhead. Each completed edit
  is one Undo step. These commands do not overwrite the other clip slot.
- A fresh drum lane uses the grid cell as the initial hit length. A manually
  trimmed or picked length takes precedence; melodic lanes still start at
  one quarter note.
