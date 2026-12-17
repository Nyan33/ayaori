# Automating a control

**Right-click a control → Create automation clip** to keep its current
setting. For example, right-click Pan on Master, then double-click the new
clip in Arrangement to enter exact values. Pan runs from −100% to +100%;
zero is centre. Right-click inside the line to add a point. Switches hold
their value until the next point. See [editing clips](PLAYLIST.md#automate-a-parameter).

**To find a parameter by touch**, click the knob at the right of Studio’s
top toolbar. Studio opens and arms the selected instrument or the selected
effect slot in Mixer. Right-click the knob to choose a different target
on that channel or pick a built-in parameter directly. The small knob in
each plug-in’s Automation strip also works. Move one control or flip a
switch. When the gesture finishes, Studio creates one
flat clip at the new value and disarms. The preset itself stays unchanged
before the clip starts. Press Esc to cancel, or use **…** to choose an
exposed parameter without moving it. Some buttons, such as a preset
browser, never send a parameter edit.

## Where the clip goes

* A ruler selection wins, even with looping off. Otherwise an active loop
  supplies its range. With neither, the clip starts at the playhead
  rounded forward to a sixteenth, for up to one local bar. An earlier
  meter change, next clip on the same target or song end can shorten it.
* The clip appears under its owning track, or on its own Master or bus
  lane. A different control can have a clip at the same time. If the
  same parameter already has an overlapping clip, Studio reveals it
  instead of overwriting it. Pick an empty range to add another.
* `Ctrl+Z` undoes a capture in one step. Moving a curve to another
  display row does not reassign the owner. Reordering an insert does not
  retarget its curves. Removing an owner or replacing an insert keeps
  its curves as **Missing**: editable, silent and never automatically
  assigned to a new device in that position. Undo restores the link.
  A project awaiting a local plug-in relink keeps its original binding.

## Try two delays

1. Insert Stereo Delay twice on one track. Set distinct slot mixes.
2. Select time on the ruler. Open the **second** delay, arm its knob
   and drag the **second** slot's Mix control in the mixer. Moving a
   control in the other window will not capture it.
3. Look for **Slot mix** and the effect's instance number in Arrangement.
   Move the second delay before the first. Its number stays the same.
4. Save, reopen and play. Changes to this curve still affect only that
   instance. A processor's internal wet/dry controls are different from
   the mix of the entire slot.

## Which controls work?

* **Studio:** track, bus and Master faders and pan, track and bus mute,
  the built-in SoundFont level, Kinu's existing eight automation targets
  and exposed parameters of built-in effects. Slot mix works separately
  from the processor. Bypass is stepped where supported; Neptunia's
  power and MIDI port are not automation targets. For coupled controls
  such as a two-axis EQ drag, choose the individual parameter in **…**.
* **AyPlug:** a compatible instrument's global, editable `AY_AUTOMATE`
  parameters with a valid range. In the generic editor, right-click
  the field or arm and edit it. A native ABI 2.1 editor owns its window;
  choose its track in the Automation strip below Studio’s transport.
  This strip disappears when the last companion window closes. Only gestures
  reported to the host are visible. Per-voice lanes and UI-only controls
  are not global parameters.
* **VST3:** in a worker-enabled build open **Project → VST3 → Instrument
  parameters…**, or the mixer's VST3 effect menu → **Parameters /
  automation…**. Arm to request the plug-in view in a separate worker
  on Windows or X11. If no compatible view is available, use the
  searchable list: right-click an eligible name, choose it via **…**,
  or change its percentage while armed. A reported, ineligible edit
  returns to the list without creating a clip. If a button sends
  nothing at all, press **Use parameter list…** in the capture frame.
  The value is normalized, not necessarily the physical unit printed by
  the vendor. Unarmed edits with OK change the plug-in state instead.
  Wait for the new render.

The VST3 path prints up to 30 seconds; it does not add a live insert
chain. The existing external print's host Mix and Bypass are static,
separate from any parameters **inside** that plug-in. A control must
be declared automatable and the processor must implement it. For
example, the Steinberg ADelay sample accepts its Delay changes but
does not apply its advertised Bypass switch to audio. Program changes,
read-only or hidden controls and unmatched callbacks do not create clips.

Studio stores a stable parameter ID, owner and device binding, not a GUI
label or screen position. A plug-in render checks the saved descriptor
against the installed device. Switch points follow the musical clock;
continuous plug-in ramps send intermediate points about once per
millisecond. The same prepared audio is used for playback and WAV export.

## Check a third-party window

An offscreen run of `desktop_vst3` checks the host list, plug-in processing
and project recall. It **does not** verify the vendor's window. On Windows or
an X11 desktop, test that path separately:

1. Load a trusted Dexed VST3 with Mono Mode off. Place two C4 + G4
   chords in consecutive bars and select just the second bar.
2. Open **Project → VST3 → Instrument parameters…**. Arm the knob. In
   the **Capture one control** window, toggle Mono in **Dexed itself**,
   without using Studio's parameter list.
3. Expect the window to close and one flat, stepped **Mono Mode** clip
   over the selection. The first chord should still play both notes.
   Undo once, then redo, save, reopen, relink if prompted and compare
   playback with WAV export.
4. Repeat on an empty range. Cancel by closing the capture window.
   No clip should appear. Arm again, click **Use parameter list…**,
   and verify the host list remains available without creating a clip.

A missing view or a capture that only works via the list is a fallback,
not a pass for step 2.
