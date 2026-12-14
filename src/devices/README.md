# Built-in instruments and mixing

These are Ayaori's own processors, not wrappers for FL Studio. No licensed
instrument, image or preset from another DAW is distributed with the project.
The project's workflow reference is the **behavior** in the [FL Studio manual](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/).
This is a design brief, not a feature checklist:

* [Mixer effect slots](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer_plugin.htm)
  and [signal flow](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer.htm):
  select from a catalog, route inserts in sequence, bypass them separately
  and keep the host blend independent of the processor's controls.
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

Built-in bass, lead, pitched WAV slots and the SF2 player support this path. SF2 bends a playing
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

Schemas 4, 5 and 6 use an optional trailing array named `slides`. Pitch-only rows
are `[note ID, offset, duration, pitch]`. Extended rows append `fine, pan,
volume`. JSON `null` in any target means "keep"; an explicit 0 is not null.
At least one target is required. In C++ an unchanged key is `-1` and other
optional fields are `std::nullopt`. Initial note fine pitch and pan can be
appended as a pair after note velocity in v4, v5 and v6. Earlier pitch-only files and
files without slides open unchanged. Hosts that cannot understand slide
data must reject it rather than silently play or save a different melody.

## Playing the rack

In [AyaoriStudio](../../README.md#build-the-studio), press **F9** or **Tab** on the canvas and click
a channel name to open its rack. Click the spectrum icon for the analyzer
or the mixer icon to get back. On compact screens the back arrow returns
to the channel bank. Double-click a track name to open its source. See
[the pre-master walkthrough](../../desktop/MIXER.md) for sockets and pinning.

The optional standalone `AyaoriRack` executable uses the same components
and opens *Thread Studies*, an editable eight-bar project.
That example starts with three tracks and a stereo master. Studio supports
up to **16 independent instrument tracks**, four groups and Master, including gaps after
deletion. Select a track, then an instrument or
effect. Amber highlights the selection. The power switch controls bypass.
The reset arrow restores the open processor's parameters without changing
its power, host Mix or position. In
Instrument, reset changes the level only; it does not discard the bank.

- In **Studio**, Space plays or pauses and Home stops. In **AyaoriRack**,
  **Play / Stop** or **Space** starts the loop or rewinds it. Scrub the
  position control in beats/ticks. The status shows the selected output
  rate. With no compatible device, playback and audition are disabled;
  editing and offline export still work.
- **Instrument**: a track with no SoundFont uses its existing built-in
  generator or an embedded WAV, if present. In the standalone Device Lab
  only, the power button loads the factory bank on first use. Studio
  never creates a bank from an empty slot. Open
  an uncompressed `.sf2` file with the folder button, then choose a named
  bank/program from the selector or step with the arrows. The mini waveform
  shows PCM from a C4 zone if present, otherwise the first zone. Pitch keys
  audition the actual track through the current inserts. Disabling SoundFont
  returns to the original generator without losing the loaded patch.
- **Utility**: input trim, stereo balance and width. Mono temporarily
  disables width without throwing the setting away.
- **EQ**: drag any numbered band horizontally to change frequency and
  vertically for gain on bells and shelves. Wheel over a band for Q.
  Pick a filter below the graph or right-click a handle. Alt-click resets
  one band. The dashed curve is the selected band; the solid curve is
  their product. These are computed transfer functions, not a spectrum
  analyser. Off, bell, two shelves, two cuts, notch and band-pass are
  available. Frequency is limited internally to 47.5% of the sample rate.
- **Delay**: choose a straight, dotted or triplet division in Sync, or
  switch it off for 1–2,000 ms. Each mode remembers its own time. Dry and
  Wet are independent. New delays start at Dry 86%, Wet 10%, Feedback 28%.
  This keeps the sum of the dry signal and its geometric series of returns
  below unity even when the preset is stacked. Existing settings are read
  literally. Feedback governs subsequent repeats, not the
  first one, and stops at 95%. Ping-pong folds only the send to mono,
  returning on the left first. The diagram forecasts repeat levels and
  spacing at the displayed BPM. The audio tap follows the actual *past*
  beat position, including tempo changes between the send and return.
- **Room**: a stereo eight-line feedback network. Set pre-delay, target
  RT60, damping and mix. The line shows the design target rather than
  an impulse measurement of a physical space.
- **Dynamics**: linked stereo peak compression with threshold, ratio,
  knee, attack, release and makeup. GR reports gain reduction before
  makeup, independently of the output level.
- **Limiter**: drive the input against a ceiling and set
  gain recovery time. History and L/R meters use the selected slot's output
  peaks, including its host blend. The GR row shows attenuation in dB. This is a sample-peak guard,
  not lookahead, oversampling, LUFS or true-peak metering. An audition
  cue is mixed separately after its own chain; avoid excessive levels.

Drag a knob vertically or use its wheel/arrow keys. Hold Ctrl for a finer
step. Right-click or press Enter for numeric entry. Double-click, Alt-click
or Home restores its default. Escape cancels a drag. A complete drag is
one Undo. A new song has no inserts. *Thread Studies* intentionally
enables some so the effects can be heard.

## Effect slots

In Studio press **F9**, choose an audio channel and click **Mixer tools**.
On **Master** and submixes, click the next numbered empty slot instead. Click a filled
row’s **name** to open its editor in a separate window. Click it again to
focus that window, including when minimized. You can compare two delays
or keep a master EQ beside the piano roll. Closing an editor does not
remove or bypass its effect. The chain runs from top to bottom. Row
numbers on the left show position. A name suffix such as **#8** identifies
a particular instance on that bus and stays with it after reordering.
Reordering is audible: for example, gain before a limiter is not the same
as gain afterwards.

- **FX n / 16** focuses the chain. Scroll over the names. Moving a row
  preserves an open window’s identity. Replacing or removing the effect
  closes that window. Undo can restore the settings; click the restored
  name to reopen it. Opening a project closes the previous project’s editors.
  The separate Rack lab keeps its embedded control surface.
- Drag a grip or name to move a row. Shift + wheel over a row moves it one
  position. The **…** or right-click menu lets you insert before, replace,
  duplicate, move or remove. A duplicate inherits parameters, power and Mix,
  not the original's recorded echo or reverb history.
- The small **Mix** knob beside each row blends the signal entering **that
  slot** with its processor output. Drag vertically, Ctrl-drag for precision,
  wheel one percent, right-click for a number or Alt-click for 100%.
  At 0% the input passes untouched but the processor keeps running. At
  100% the result is exactly what the processor produces, including its own
  Dry and Wet settings. At 30% the result is 0.70 × input + 0.30 × output.
  To blend only the delayed return, first set the delay's Dry to 0 and
  Wet to 100. **Power off** bypasses DSP and clears that instance's tail.
- With list focus, Up/Down selects, Enter opens the editor and Shift +
  Up/Down moves. B toggles
  bypass; Left/Right changes Mix; Ctrl+D duplicates; Delete removes.
  Edit → Undo and Redo include whole gestures and structural edits.
- A limiter is an ordinary insert, not a hidden safety stage. Put it last
  on Master at 100% if its sample ceiling should affect the entire mix.
  Dry blend, subsequent gain or summing can otherwise exceed that level.
  Start monitoring at a low volume.

The catalog in [fx.hpp](fx.hpp) admits seven built-in stereo effects:
Utility, EQ, Delay, Room, Compressor, Limiter and
[Neptunia](../../desktop/NEPTUNIA.md). SoundFont is a source.
The [optional VST3 worker](../../desktop/LIBRARY.md#load-a-vst3) uses a
separate slot before the native chain and does not host vendor GUIs.
Registration requires a real processor, unique stable key, validatable
settings and serialization, an editor, and verified playback and export.
Neptunia’s analysis latency is compensated. Echo time and reverb pre-delay
are intentional musical effects, not processing latency.

Each active audio track, group and Master can hold up to **16** inserts apiece, including
bypassed ones.
The fixed bound limits processing, meter storage and history; the seventeenth
addition is disabled and never silently replaces another effect. The loader
rejects an oversized chain. On a given bus, slot IDs are positive integers
below 1,000,000,000 and never recycle on deletion. Replacing a device
allocates a fresh ID. Prepare processors off the audio thread. An active
four-beat delay reserves up to four seconds of stereo float samples at the
slowest supported tempo (about 1.54 MB at 48 kHz). Memory and CPU costs
scale with active instances and concurrent streams. The cap is not a
guarantee that every device can meet its audio deadline with a full rack.

## Project files and audio

**File → Save As** writes a project. With a custom SF2 this also copies the
bank beside the manifest as `ayaori-<sha256>.sf2`. Keep those files together.
Only share banks you have the right to redistribute. The hash detects
missing or changed content, not authorship. Missing, linked or altered banks
are rejected rather than substituted. A failed load does not install a
partially read project. The generated factory bank needs no external file.

[The shared codec](../../desktop/FORMAT.md) reads v1 through v16. Three-track
projects keep their original wire layouts unless a newer feature is used.
The device payload in v5 and v6 saves three instruments and four ordered
chains. Kinu uses v7/v8, external bindings v9. The v10 playlist stores
16 instruments and 17 chains, including default entries for vacant slots.
Version 11 keeps these addresses and separates source loops, movable
placements, automation spans, song length and the playback loop.
Versions 12–15 cover MIDI ports, Neptunia scale state, long note
sources and native instrument bindings.
The old fourth chain maps to Master, never track 4. Schema 16 places
four group chains after Master in storage, not in processing order.
A chain stores its next ID,
count, then rows of [ID, catalog key, host Mix, processor parameters]. Power
is the first processor parameter. Unknown keys, bad counts, duplicate IDs
and out-of-range values are rejected. The loader never resolves a key as a
library path. v4 imports keep each enabled or customized processor in the
original order, including bypassed edits and the final master limiter.
Untouched disabled v4 placeholders disappear. Work on copies.

[Studio's export dialog](../../desktop/EXPORT.md) offers the master mix and
individual wet stems. In the standalone lab, **File → Export WAV** renders a separate immutable copy of the current
song, not whatever reaches the sound card. It writes stereo PCM16 at the
selected 44.1/48 kHz rate, 48 kHz if no output is available. The file stops
at the end of the arrangement, not the current loop. Loops and explicit
seeks clear effect history.
Volume/pan and pitch automation attached to a held note can be reconstructed
at any position. Unchanged audio lines keep their tails across compatible
live edits. Changing the delay length or sample rate can clear affected
storage; arbitrary edits are not guaranteed click-free.

## Implementation and limits

- `State` in `Song` and `Plan` owns value settings and shared immutable banks.
  Rack arrays and processor banks are allocated away from the stack before
  playback. Empty slots are not processed. The Master tap follows the 16
  track taps, not the last currently occupied track.
  `Stream` pairs the immutable plan with mutable processor state. Render
  through it or `Player`; the legacy free `render` function is intentionally
  a dry, stateless generator and cannot run a feedback chain.
- Signal order: SF2 if enabled, otherwise WAV or generator → track
  gain/mute and balance → ordered track effects → optional group chains
  and their post-insert pan, mute and faders → Master effects → main pan
  and level. Automation here targets tempo, track gain and mute.
  Processor knobs and host Mix are live edits, not automation
  lanes. Compatible stream swaps match processor state by bus, ID and type,
  not row number. Pause retains the playhead and effect memory. Stop rewinds.
  The host can disable transport looping; the standalone lab loops by default.
- The [SoundFont 2.04 specification](https://www.synthfont.com/sfspec24.pdf)
  informs our in-tree loader. It reads the PCM16 base layer of uncompressed
  non-ROM SF2 files up to 256 MiB each, key/velocity zones, loop modes,
  tuning, pan, attenuation, exclusive classes and basic amplitude envelopes.
  Limit: eight layers per note and 64 active layer voices per track. Additional
  layers are skipped. At capacity, prefer a releasing voice, then the earliest
  key-up. No SF3, arbitrary modulation matrices, full filter/LFO model,
  embedded effects or promise of bit-identical playback in another host.
- The two original patches are generated by [factory_bank.cpp](factory_bank.cpp),
  not harvested from a sample library. The EQ uses normalized biquads
  based on the [W3C Audio EQ Cookbook](https://www.w3.org/TR/audio-eq-cookbook/).
  [SHA-256](https://csrc.nist.gov/pubs/fips/180-4/upd1/final) is implemented
  in this tree and checked against known vectors.
- The headless engine has no third-party library dependency. The optional
  application uses Qt 6 Widgets and Multimedia; its interaction tests use
  Qt Test. These are build dependencies, not bundled Qt binaries. Consult
  [Qt licensing](https://doc.qt.io/qt-6.8/licensing.html) and the notices
  supplied with your Qt distribution before packaging it. See the
  [Blender source and artwork terms](artwork/README.md).

## Reproducible checks and examples

From a Linux Qt build directory, use an **empty** output folder:

```sh
out="$(mktemp -d)"
QT_QPA_PLATFORM=offscreen ./desktop/AyaoriStudio --smoke-fx "$out/studio"
./device_bank "$out/Thread-Studies.sf2"
./device_export "$out"
./device_slides "$out"
QT_QPA_PLATFORM=offscreen ./src/devices/ui/ayaori_rack_test "$out"
QT_QPA_PLATFORM=offscreen ./src/devices/ui/AyaoriRack --smoke "$out"
QT_QPA_PLATFORM=offscreen ./src/devices/ui/ayaori_inserts_test "$out" ./src/devices/ui/AyaoriRack
```

The first command drives F9, the channel list, ten insertions, two parameter
edits, bypass, host Mix, reordering and undo/redo. It reopens both v6 and v5,
captures 1440 × 900 and narrow views and compares every sample read from the
Studio playback stream with the stereo PCM16 master from File → Export.
The second command produces the generated sound bank. The next two export the
mix and note-expression examples as WAV/project pairs. The widget test drives
preset changes, auditions, EQ edits, Delay, bypass, exact numeric entry, undo
and meters. It captures wide and narrow views. The executable smoke uses
real Qt buttons, project and WAV paths, then compares every PCM sample read
from the audio source with the WAV. This mode never opens an audio device.
The last command operates the real catalog and controls on Bass. It adds
ten delays, changes two, bypasses #7, sets #8 to 30%, moves #10 to row eight
and verifies Undo, Redo and project reload. The application opens that
project, writes the WAV and a window capture under the host subdirectory,
then checks every playback sample and proves the result differs from bypass.
The separate `--device-smoke <empty folder>` mode intentionally **plays**
about 3.5 seconds on the default stereo output, stores a reference WAV and
window capture, and reports what the backend processed. Start at a safe
monitor level. It does not record a microphone, measure latency, or prove
that a speaker produced sound.
