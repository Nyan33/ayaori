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

## Playing the rack

Build the optional [Qt rack](../../README.md#device-rack) and run
`AyaoriRack`. It opens *Thread Studies*, an editable eight-bar project.
These are the prototype's fixed three tracks and a stereo master, not an
extra mixer drawn over the piano roll. Pick a track, then a device. The
amber tab underline means **selected**; its lamp means **processing**.
Use the power button to compare with bypass. The reset arrow restores
the open processor's parameters without turning it on or off. In
Instrument, reset changes the level only; it does not discard the bank.

- **Play / Stop** or **Space** starts the loop or rewinds it. Scrub the
  position control in beats/ticks. The status shows the selected output
  rate. With no compatible device, playback and audition are disabled;
  editing and offline export still work.
- **Instrument**: a track with no SoundFont uses its existing built-in
  generator. The power button loads the factory bank on first use. Open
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
  Wet are independent. Feedback governs subsequent repeats, not the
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
- **Limiter** (Master only): drive the input against a ceiling and set
  gain recovery time. History and L/R meters use measured post-chain
  peaks. The GR row shows attenuation in dB. This is a sample-peak guard,
  not lookahead, oversampling, LUFS or true-peak metering. An audition
  cue is mixed separately after its own chain; avoid excessive levels.

Drag a knob vertically or use its wheel/arrow keys. Hold Ctrl for a finer
step. Right-click or press Enter for numeric entry. Double-click, Alt-click
or Home restores its default. Escape cancels a drag. A complete drag is
one Undo. All inserts in an untouched project are bypassed; the separate
*Thread Studies* example intentionally enables a few so the effects can
be heard.

## Project files and audio

**File → Save As** writes a project. With a custom SF2 this also copies the
bank beside the manifest as `ayaori-<sha256>.sf2`. Keep those files together.
Only share banks you have the right to redistribute. The hash detects
missing or changed content, not authorship. Missing, linked or altered banks
are rejected rather than substituted. A failed load does not install a
partially read project. The generated factory bank needs no external file.

This branch reads v1/v2 and v4. Projects with an empty rack and no note
expression still write v2. Otherwise v4 carries the rack and note expression.
The separate desktop branch's v3 and a future joint schema are **not**
implemented in this build. The rack window asks for a new filename after
opening v1/v2. Test experimental builds on copies.

**File → Export WAV** renders a separate immutable copy of the current
song, not whatever reaches the sound card. It writes stereo PCM16 at the
selected 44.1/48 kHz rate, 48 kHz if no output is available. The file stops
at the end of bar eight. Loops and explicit seeks clear effect history.
Volume/pan and pitch automation attached to a held note can be reconstructed
at any position. Unchanged audio lines keep their tails across compatible
live edits. Changing the delay length or sample rate can clear affected
storage; arbitrary edits are not guaranteed click-free.

## Implementation and limits

- `State` in `Song` and `Plan` owns value settings and shared immutable banks.
  `Stream` pairs the immutable plan with mutable processor state. Render
  through it or `Player`; the legacy free `render` function is intentionally
  a dry, stateless generator and cannot run a feedback chain.
- Signal order: generator or SF2 → track gain/mute → Utility → EQ → Delay
  → Room → Compressor, then sum into the same five inserts on Master and
  apply the master limiter last. Automation in this branch targets tempo,
  track gain and mute. Processor knobs are live edits, not automation lanes.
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
./device_bank "$out/Thread-Studies.sf2"
./device_export "$out"
./device_slides "$out"
QT_QPA_PLATFORM=offscreen ./src/devices/ui/ayaori_rack_test "$out"
QT_QPA_PLATFORM=offscreen ./src/devices/ui/AyaoriRack --smoke "$out"
```

The first command produces the generated sound bank. The next two export the
mix and note-expression examples as WAV/project pairs. The widget test drives
preset changes, auditions, EQ edits, Delay, bypass, exact numeric entry, undo
and meters. It captures wide and narrow views. The executable smoke uses
real Qt buttons, project and WAV paths, then compares every PCM sample read
from the audio source with the WAV. This mode never opens an audio device.
The separate `--device-smoke <empty folder>` mode intentionally **plays**
about 3.5 seconds on the default stereo output, stores a reference WAV and
window capture, and reports what the backend processed. Start at a safe
monitor level. It does not record a microphone, measure latency, or prove
that a speaker produced sound.
