# Mixing through a pre-master

Open **Mixer** with **F9** or press **Tab** from an editing canvas. Press
Tab again to return to the previous canvas. Tab inside forms, plug-in
windows and keyboard focus chains still moves between controls.

A new song has one permanent output, **M · Master**, and no instrument
tracks. Master stays on the left when the bank scrolls. Its pan and level
follow its effects. Click **Reset peaks** to clear the peak holds, not the
mix. The spectrum key opens the analyzer for the selected channel.

## Example: instrumental and vocals through one fader

1. With both tracks in the song, choose **+ Bus** and name it **Pre-Master**.
   Right-click its name and choose **Pin next to Master**. Pinning changes
   the layout, not the signal.
2. Select **Instrumental**. The orange socket is its output. Right-click
   the socket below **Pre-Master** and choose **Route to this bus only**.
   Repeat for **Vocals**. The output button above the strips lists the
   destinations and offers the same actions for off-screen channels.
3. Select **Pre-Master** and check its cable to **Master**. Insert an EQ
   from an empty numbered slot. Pull down its fader: both
   tracks get quieter, with no second dry path. Add a peak limiter on
   **Master** for the entire mix.
4. Save and reopen. Cables, pinning, effects, mix settings, pan and levels
   are part of the song. The Master export uses the same graph as playback.

Left-clicking a destination socket or pressing Space/Enter toggles just
that send. Keeping two sends active mixes *both*, including any shared
audio where their paths meet. Sends run at unity after the source strip.
A channel with **No output** still meters but makes no contribution to
Master. A group can feed another group, never itself or a path back to
itself. Right-click a group name to rename, unpin or remove it. Removal
disconnects the group's inputs; it does not silently reroute them to
Master. Use **Undo** to recover the group, its effects and cables.

## Sources and inserts

- Click a channel name to see its compact effects chain. Double-click
  a track name to open the instrument, or right-click for **Open
  instrument** and **Replace instrument**. Older drum sources have Kick,
  Snare and Hat pads; they do not need a SoundFont.
- Click **any empty slot** on a track, group or Master. The ten initial
  positions are independent: choosing 07 leaves 01–06 free. Drag the grip
  to move a processor to a gap or reorder occupied positions. A long chain
  scrolls and can grow to 16 processors. Removing a processor leaves its
  position available. Gaps and order are saved with the song.
- The slot menu lists installed compatible AyPlug effects, such as
  [Neptunia](NEPTUNIA.md), above Stereo utility, Parametric EQ, Stereo delay,
  Room reverb, Compressor and Peak limiter. The six tools are host processors, not
  third-party entries in the plug-in catalog. A legacy Neptunia insert
  still opens with its own settings.
- Click an effect name to open its own closable window. Bypass, Mix,
  reorder, duplicate and remove remain in the chain. Closing the window
  does not remove or bypass the processor.
- **+ Plug-in** opens the searchable effect picker. On compatible tracks
  **VST3 · Before slots…** adds a separate VST3 processor **before** the
  numbered chain. Use **VST3…** for Mix, bypass, relink or detach. VST3
  is not offered on Master, groups or tracks with AyPlug instruments.
  A MIDI Out strip sends notes by internal port, not audio.

This version has four optional group buses in addition to the sixteen
track slots. Individual track stems are taken before the group and Master
effects. They need not sum to the processed Master export.

The four 72×72 connector faces in [art/mixer](art/mixer) are original
Ayaori artwork under GPL-3.0-only. The interface renders them at 24×24
logical pixels with 32-pixel hit areas, or 44 in touch mode.
