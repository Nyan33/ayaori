# Interaction decisions

The reference is the task, not the skin. No external icons, samples or UI assets.

| Source | Decision for this prototype |
| --- | --- |
| [FL Studio: Playlist](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist.htm) and [Piano roll](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll.htm) | Start with an empty grid. Create an instrument at the track header, then double-click a slot or use F7 for a dedicated note editor. A meter marker changes counting, never the positions of notes. |
| [FL Studio: Automation clips](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist_automationclip.htm) | A right-click on a control creates a curve in the arrangement. Non-overlapping clips can address the same parameter. Make the automated state visible at the control. No competing tempo window. |
| [Live: Arrangement](https://www.ableton.com/en/live-manual/12/arrangement-view/) | Click or drag the ruler to seek. Ctrl-drag to set a loop; move the brace or trim its ends independently of pattern repetition. |
| [Live: Browser](https://www.ableton.com/en/live-manual/12/working-with-the-browser/) | Drop below tracks to create a channel. Over a track, name the replacement target; ask before changing its source. Enter in the general sound list creates a track. |
| [Live: Editing MIDI](https://www.ableton.com/en/live-manual/12/editing-midi/) | Separate key highlighting from edit-time pitch snapping. Choosing a scale is not a destructive quantize command. |
| [FL Studio: Mixer effect slots](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer_plugin.htm) | An empty slot opens the picker. Click an occupied name to open its editor. In Studio a second click focuses it instead of closing it. The bypass and blend stay in the mixer. |
| [Bitwig: Common Browser Elements](https://www.bitwig.com/userguide/latest/common_browser_elements/) | Use one searchable list for the sidebar and insertion flows. Down Arrow from search and Up Arrow from the first row move focus. Browsing and preview do not insert a device or consume Undo. |
| [Live: Managing files and sets](https://www.ableton.com/en/manual/managing-files-and-sets/) | Separate application preferences from song state. Put render range and source in File → Export. |
| [Cubase: Audio mixdown](https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/export_audio_mixdown/export_audio_mixdown_to_audio_files_mixing_down_t.html) | Make aligned stems a single operation, not a series of manual solos and bounces. |

Keep depth on tactile controls and leave the browser, timeline and note grid flat.
No wordmark in the editor. Track headers are names and level states, not instrument cards.
F9 has its own mixer surface. Native effect windows follow their instances,
not the selected channel, and stay available while editing notes. Normal selection
uses the system arrow; a resize or drag cursor indicates a real gesture.
Length and velocity appear in note context, not as permanent strips. Undo
and Redo stay in Edit and on the keyboard.
These are design constraints; see the verified workflow in the README for shipped scope.

## Desktop touch layout

In Options → Editing, select **Larger controls for touch**.
The same editors use larger buttons and wider gesture targets.
The transport stays put. File, Edit, View and Project collapse into **⋯**
on narrow windows. Taller browser rows support [kinetic scrolling](https://doc.qt.io/qt-6/qscroller.html).
On the roll, slide a finger vertically over the key strip to change pitch
range. Spread fingers over the note grid for a closer view or pinch them
together for context. The first draft is cancelled when a second finger
joins. The [Qt touch sequence](https://doc.qt.io/qt-6/qtouchevent.html)
must end before another edit can begin. This does not claim phone support.

## Per-note slides and colour groups

Choose a numbered colour in the Piano Roll toolbar. An ordinary choice
only affects new notes and slides. Shift-click a colour to also recolour
the selection, or choose **Apply to selected notes** for the current
colour. One undo restores the entire edit. Short notes show their group
on hover. Keyboard focus can move around the 4×4 palette with the arrow
keys. Enter chooses, Shift+Enter also applies, Escape cancels.

Click the triangle or press **S** to toggle Slide on supported instruments.
Draw a slide in the same colour
as the held notes. The triangle sits in the lower-right corner. Its start
sets when the movement begins; its length is the transition time. A slide
is a separate, silent note. Drag to move it, resize its right edge,
right-click to remove or double-click to edit. Its target level can reach
zero without starting another voice. The velocity lane controls the attack
of ordinary notes and the target level of slides; Pan and Fine pitch use
the same controls where supported.

Two octave doubles can bend in opposite directions: draw the lower voice
and its target in group 2, the upper voice and its target in group 16.
A chord within one colour moves by the interval from its highest held note
to the target. An unattached target in a rest does nothing. An overlapping
target in the same colour is rejected, not substituted for the first.
The colour does not select a MIDI channel. MIDI export keeps the attacks,
not synthetic trigger notes or channel-wide pitch bends. AyPlug instruments
must advertise per-voice glide; that path is pitch only.

Older slides explicitly attached to one voice remain editable. To add
one, select the held note, press **S** and Alt-drag inside its time span.
Only an attached slide inherits unchecked properties, follows its owner
and limits how far its owner can be shortened. The target-note grammar
is informed by the [FL Studio Piano Roll](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll.htm).
Run `--smoke-slides DIR` for the legacy path and `--smoke-timeline DIR`
for grouped drawing, recolouring, duplication and reopening.
