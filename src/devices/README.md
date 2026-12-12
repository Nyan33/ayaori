# Built-in instruments and mixing

These are Ayaori's own processors, not wrappers for FL Studio. No licensed
instrument, image or preset from another DAW is distributed with the project.
The project's workflow reference is the **behavior** in the [FL Studio manual](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/).
This is a design brief, not a feature checklist:

* [SoundFont Player](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/SoundFont%20Player.htm): keep a bank loaded while changing
  its bank/program patch by name. Don't conflate a patch change with opening
  a different file.
* [Parametric EQ 2](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Parametric%20EQ%202.htm):
  seven draggable bands, wheel bandwidth, per-band reset and fine adjustment.
  Show the **calculated** response. Don't present it as a live FFT.
* [Delay 3](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Delay%203.htm):
  independent dry and wet output levels, note sync or milliseconds, feedback
  distinct from the first return, and alternating stereo repeats. Bound feedback
  below self-oscillation. When synced, follow song time, not just the starting BPM.
* [Limiter](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Limiter.htm):
  distinguish compressor threshold/ratio and limiter ceiling. Show gain reduction
  independently of output peaks. A sample-peak guard is not a true-peak meter.
* [Balance](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Balance.htm):
  a small gain and balance stage, separate from the channel fader.

Use original typography, artwork, layout and lighting. Keep device controls
in the mixer's rack, never over the arrangement.

## Slides

The [Image-Line piano roll manual](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll.htm)
informs the gesture and duration, not the graphics. Ayaori attaches each target
to **one existing held note**, not to the whole channel or a group of notes.
The slide starts at a relative tick offset and reaches the target pitch over
its own duration. That pitch holds until the next slide or release. A target
does not start a new note, retrigger the envelope or change a neighbouring voice.
Times are non-overlapping sixteenth-note cells inside the held note.

Built-in bass, lead and the SF2 player support this path. SF2 bends a playing
sample, without jumping to another key zone. The percussion generator does
not accept slides. No third-party VST, MPE, channel bend or MIDI export
support is implied. A future adapter must demonstrate per-note capability.

Targets are independent. MIDI key 24–95, fine pitch in cents (−1200…1200),
pan (−100…100), and volume (0…127) are available through
`slideCapabilities(song, track)`. The first state takes the original key, note
fine pitch and pan (both default to 0), and note-on velocity as the initial
volume. A slide interpolates linearly in semitone, pan, and amplitude space
from that state to the supplied targets; each omitted target holds its last
value. Slide volume never changes the attack velocity or the SF2 layer.
Centre pan retains the original stereo image, the extremes put the louder
channel on the selected side. Tempo ramps use shared clock anchors every
60 ticks. The integral of pitch, not a phase reset, drives oscillators and
sample cursors even after seeks. A silent final target stays silent.

Schema 4 uses an optional trailing array named `slides`. Pitch-only rows
are `[note ID, offset, duration, pitch]`. Extended rows append `fine, pan,
volume`. JSON `null` in any target means "keep"; an explicit 0 is not null.
At least one target is required. In C++ an unchanged key is `-1` and other
optional fields are `std::nullopt`. Initial note fine pitch and pan can be
appended as a pair after note velocity in v4. Earlier pitch-only files and
files without slides open unchanged. Hosts that cannot understand slide
data must reject it rather than silently play or save a different melody.
