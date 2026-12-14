# Interaction decisions

The reference is the task, not the skin. No external icons, samples or UI assets.

| Source | Decision for this prototype |
| --- | --- |
| [FL Studio: Playlist](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist.htm) and [Piano roll](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll.htm) | Start with an empty grid. Create an instrument at the track header, then double-click a slot or use F7 for a dedicated note editor. A meter marker changes counting, never the positions of notes. |
| [FL Studio: Automation clips](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist_automationclip.htm) | A right-click on a control creates a curve in the arrangement. Non-overlapping clips can address the same parameter. Make the automated state visible at the control. No competing tempo window. |
| [Live: Arrangement](https://www.ableton.com/en/live-manual/12/arrangement-view/) | Drag the ruler to set a loop; move the brace or trim its ends independently of pattern repetition. |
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

## Per-note slides (when the engine advertises support)

The [FL Studio piano roll](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll.htm)
informs the target-note grammar: a separate rectangle at the target pitch,
duration given by its width, triangle in the lower-right corner. Ayaori binds
the rectangle to exactly one held note instead of applying a channel bend or
pitching an entire chord. Select the held note, press S, drag the target, then
move it, resize the right edge, or right-click it to remove it. Adjacent slides
don't overwrite each other. Shortening a held note stops at its last slide.
Double-click a target for the supported voice properties. Unchecked means
inherit, not zero. Volume is a level along the held voice; the velocity lane
still describes its original attack. Only a vertical drag enables pitch for
a parameters-only target. Neither slides nor channel-bend fallbacks are
offered for unsupported instruments. Studio runs `--smoke-slides DIR` as a regression check.
