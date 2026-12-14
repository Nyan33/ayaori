# File → Export audio or MIDI

Studio takes one immutable snapshot, renders outside the device callback,
then publishes the completed output. Cancel or a write failure leaves the
previous file intact. An existing stems folder is never merged or replaced.
A filename without a directory is relative to the project folder (Music,
or the home folder if unavailable, for an unsaved project).

Add at least one instrument track before exporting. The source list shows
only active tracks (up to 16), with their current names and slot numbers.
An active track can be empty or muted; it still has a place in a stem set
or MIDI file. Removing a track leaves the other slot numbers unchanged.

- **Master mix:** all audible tracks, including the selected sound sources,
  balance, automation, serial track inserts, master inserts and master fader.
  No implicit normalization. PCM16 reproduces the reference mix;
  PCM24 rounds and saturates; IEEE float32 retains peaks above full scale.
  Mono averages the stereo channels. Choose 44.1, 48 or 96 kHz.
- **One track** or **All tracks as stems:** after each track's effects, before
  master effects and fader. All stems are rendered together in one pass,
  with identical timing and the same samples as separate track exports.
  Each filename starts with its two-digit slot number, e.g. `04 Lead.wav`.
  Reserved filename punctuation becomes underscores; duplicate labels and
  gaps in numbering are safe. Mute automation silences the input to the
  inserts; existing returns can ring out. To rebuild
  the mix, sum the floating-point stems and run the master chain and fader
  once on that sum, not on the individual tracks.
- **MIDI Type 1:** a conductor track plus all note tracks, or the selected
  one. Notes retain attack velocity, placement repeats and arrangement trims.
  Each active track gets a distinct MIDI channel, preserved when exporting
  just that track. The first native drum generator uses channel 10. Others
  take channels 1–9 and 11–16 in slot order, preserving the original Bass
  1 and Lead 2. With 16 melodic tracks, the last uses channel 10; check the
  receiving synth's percussion mapping. Mutes are ignored intentionally:
  this is note interchange, not a mix. Clock resolution is 960 PPQ.
  Every meter marker is exported, with the current meter and tempo restored
  at the beginning of a slice. Linear BPM ramps are converted to stepped tempo
  events using an integrated, adaptive approximation. Long holds carry
  fractional microseconds forward. Each track is measured, then streamed
  in order using at most one source pass of note events at a time. No
  audio, plug-ins, program changes, mixer data, or channel-wide bends for slides.

## MIDI-controlled vocal effects

MIDI Out sends notes but no audio. Its own WAV stem is silent. The receiving
audio stem includes Neptunia processing, even when exported without the MIDI
stem. The renderer aligns the compensated audio paths, including partial
wet/dry blends. The normal MIDI Type 1 export includes the sender notes;
it does not serialize Studio's private port numbers or perform pitch analysis.

## Range

- **Entire arrangement** (default) ends at the farthest occupied placement
  or automation clip, or the minimum length in Project settings if longer.
  A new Studio song follows its content. An empty song with no explicit
  minimum starts with a workspace of 32 quarter notes. Projects from v1–v10 retain
  that minimum until changed. Short loops, the playhead and the visible
  viewport never truncate or pad a full export.
- **Span of …** follows the selected placement, including its repeats and
  trims. It selects a time range, not a solo; pick the track separately.
- **Loop region** exports one pass of the explicit loop, even if the loop
  extends past the song. It is not an instruction to repeat the whole mix.
- **Custom bars** includes the chosen last bar, even when shortened by a
  marker. It may extend beyond the song to capture a decay or leave silence.

Internally ranges are half-open. The first and exclusive end ticks are
converted independently with the project's tempo map, then the frame
addresses are subtracted. This avoids cumulative drift across repeats
and keeps selected exports aligned with the full file.

A note already sounding at the beginning of a WAV slice retains its phase.
When needed the renderer primes a private chain to preserve earlier
echoes and dynamics, skipping only leading silence known to be inert.
This can take longer than a dry slice. In MIDI the same note restarts at
time zero with its remaining duration. The end cuts off all voices: there
is no hidden tail or extra frame.

## Output size

WAVs use 2,048-frame output blocks, not one song-sized PCM buffer. Files
whose RIFF size would exceed the unsigned 32-bit field automatically use
**RF64** with a 64-bit `ds64` chunk, retaining the `.wav` extension. This
decision is per file, not the sum of stem sizes. For software without
RF64 support, choose a shorter range, fewer channels or a lower sample
rate. This does not change the separate short-sample import limits or
the [VST3 worker's restrictions](../experiments/vst3-host/README.md#build-and-limitations).

Format references: [Microsoft WAVEFORMATEX](https://learn.microsoft.com/en-us/windows/win32/api/mmreg/ns-mmreg-waveformatex),
[EBU Tech 3306 (RF64)](https://tech.ebu.ch/docs/tech/tech3306v1_1.pdf#page=8)
and [Standard MIDI Files](https://midi.org/standard-midi-files).
