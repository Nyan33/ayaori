# Neptunia · voice processor

This is an original monophonic vocal effect with stereo I/O, not an
instrument. A held MIDI pitch guides the pitch of live audio. No sound is
generated from silence. Releasing all notes returns to the incoming pitch,
or the nearest allowed note if Auto correction is enabled. Transposition is downstream
of pitch correction. The vocal envelope can move independently of the
fundamental. Multiple held notes select a single target, not a chord.

## Reference and scope

The [Reason 12 Neptune manual](https://docs.reasonstudios.com/reason12/neptune-pitch-adjuster-and-voice-synth)
describes the monophonic MIDI route to Pitch Adjust separately from the
polyphonic Voice Synth. It also distinguishes fixed Transpose from Formant.
Our effect follows the first route. It does not copy proprietary algorithms,
graphics or presets. There is no custom tuning, catch zone, harmony
generator, vibrato controller or polyphonic pitch separation in this DSP.

### Alternative methods considered

* [YIN, de Cheveigné & Kawahara](https://doi.org/10.1121/1.1458024):
  a cumulative-normalized lag difference and interpolated minima help to
  distinguish a weak fundamental from subharmonics. Use a short bounded
  voice-range analysis instead of assuming the strongest peak is the pitch.
* [Praat overlap-add](https://praat.org/manual/overlap-add.html) copies
  pitch-synchronous grains and leaves unvoiced intervals alone.
  [Praat Change speaker](https://praat.org/manual/Sound__Change_speaker___.html)
  combines resampling with pitch and duration changes. Time-domain grains
  are economical, but pitch jumps can leave strong old harmonics and
  independent envelope motion still needs a second operation.
* [CheapTrick, Morise](https://doi.org/10.1016/j.specom.2014.09.003)
  illustrates the value of an F0-dependent spectral envelope. Instead of
  running an offline vocoder with per-call scratch allocations, our design
  analyzes a synchronous cycle and interpolates its harmonics while driving
  an independent synthesis phase. The envelope is sampled at a separate
  frequency ratio. Unreliable segments and attacks use time-aligned input.
  This is a separate implementation, not WORLD, Praat or Reason code.

Fixed look-ahead is 24 ms rounded up to a sample. The host should submit
notes and parameter changes at **input time**, delay parallel dry paths by
the same number of frames, and flush that many zero frames after the final
input when trimming an offline render. Keep state across callback boundaries.

## Auto correction, tonic and scale

The first six controls keep their IDs, values and defaults. The old
`Parameters::chromatic` switch (8206) now means **Auto correction**.
A legacy preset with just those six values defaults to C and Chromatic.
The added selectors are discrete; changes are aligned with input audio.

* **Tonic** (8207) is a pitch class from C (0) to B (11), one step per
  semitone. Chromatic keeps the stored tonic but ignores it completely,
  even during a held boundary. Turning Auto off keeps both choices.
* **Scale** (8208) repeats the following steps above the tonic across
  octaves: Chromatic (0) allows all notes; Major (1) allows 0, 2, 4, 5,
  7, 9, 11; Natural Minor (2) allows 0, 2, 3, 5, 7, 8, 10; Harmonic
  Minor (3) allows 0, 2, 3, 5, 7, 8, 11. The last scale has a three-
  semitone gap between its sixth and seventh degrees.
* The nearest note is selected in semitones, not by raw Hz. At an exact
  tie on first acquisition the higher note wins. An existing target stays
  selected through five cents beyond its midpoint with either adjacent
  allowed note. A fresh scale, a relevant tonic change or a new voiced
  segment acquires without inheriting that hold. The original Chromatic
  rounding and 55-cent threshold remain unchanged.
* A held MIDI pitch always wins, even outside the scale. On the final
  release or panic the current scale is reacquired only if Auto is on.
  Otherwise pitch correction is inactive; Transpose and Formant still work.
  Neither choosing a scale nor holding a key makes silence play a note.
* `Telemetry::chromaticNote` is the current automatic target in **any**
  scale, before Correction, Speed and Transpose. It is -1 with held MIDI,
  Auto off or no voiced input. This is a target, not a measured output.

## Timing and state

The engine has a single owner. Call `prepare(rate)` on a worker, not the
audio thread. A successful prepare takes 8–192 kHz and allocates all storage.
It preserves the parameter values but discards live audio and note history.
Use `swap` to hand the complete state to another instance of the same
timeline. A move assignment also swaps state; destroy the retired engine
on a non-audio thread. The engine is not an atomic shared object. Publish a
copy of `telemetry()` from the process owner through a host-side queue.

- Interleaved float stereo; in-place or non-overlapping input/output are
  supported. Passing no input advances silence, including the final flush.
- An empty note stack without Auto correction, Transpose or Formant passes the
  delayed input exactly once the short release crossfade has finished.
  Note IDs are nonzero and paired with MIDI lanes 0–15. The newest held
  note wins; a matching release reactivates the previous one. The bounded
  stack holds 256 entries. An overflow retires the oldest held identity.
  Panic releases targets at input time; reset also clears audio history.
- Speed is the time to cover 95% of a step in semitones. Glide is a
  constant-rate ramp over held notes, preceding the tracking filter.
  At zero both controls respond immediately; synthesis crossfades smoothly.
  Correction interpolates from input pitch to the chosen pitch in semitones.
  A held MIDI pitch takes priority over any automatic scale target.
- The analysis clock advances by `Engine::analysisHopFor(rate)` frames
  (about 4 ms), independent of process block size. At 48 kHz this means
  192 frames per hop and 1,152 frames of algorithmic latency. For bit-exact
  range renders, replay from a known aligned reset point or transfer the
  entire live state. Truncating only the leading latency does not recover
  oscillator phase or legato state in the middle of a sustained voice.

## Scope of verification

The detector searches approximately 64–980 Hz on the stronger input channel.
The two channels should represent one pitched performance, not a stereo
music mix. Targets are bounded to 32 Hz through the lower of 3,500 Hz and
42% of the sample rate. Each synchronous cycle has at most 128 partials.
Only resolved harmonics inform the spectral envelope. An isolated sine has
no measurable formants. Large shifts, dense background noise, very low
voices and rapid changes of singer can cause audible timbral changes,
dry segments or octave errors. There is no promise of identical character
voices, polyphonic processing, or a zero-latency monitor. Leave headroom:
processing is floating point and no master limiter is inserted.

The `dsp_scale` test reads settled pitch from output samples, not just
the displayed target. It covers every tonic and scale, 1/2/3-semitone
gaps, octave boundaries, out-of-scale MIDI takeover, release and changes
during a sustained note. At 8 kHz an input near 972 Hz has barely eight
samples per cycle: error can approach 2.1 cents even when the selected note
is correct. That fixture matches the same explicit MIDI target exactly.
This is a low sample-rate detector limit, not a different set of degrees.

A reproducible listening example is built by `tests/dsp_phrase.cpp`.
Run the corresponding executable with a **new** WAV path for a 6.54-second
comparison: synthetic input (0.00), five-note MIDI guide (2.18), identical
MIDI guide plus a five-semitone upward formant shift (4.36). The input is
generated from oscillators with five different resonance profiles, not a
recording, game sample or voice model. Inspect the separate pitch, envelope,
transient, timing, legato, multichannel and real-time tests for tolerances.
The allocation counter covers C++ heap calls during processing in a normal
build; it is disabled when running with an instrumented allocator. A passing
offline test is not a hardware latency or overrun guarantee.
