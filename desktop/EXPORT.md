# File → Export audio or MIDI

Studio takes one immutable snapshot, renders outside the device callback,
then publishes the completed output. Cancel or a write failure leaves the
previous file intact. An existing stems folder is never merged or replaced.
A filename without a directory is relative to the project folder (Music,
or the home folder if unavailable, for an unsaved project).

- **Master mix:** all audible tracks, including balance, automation and master
  level. No implicit normalization. PCM16 reproduces the reference mix;
  PCM24 rounds and saturates; IEEE float32 retains peaks above full scale.
  Mono averages the stereo channels. Choose 44.1, 48 or 96 kHz.
- **One track** or **All tracks as stems:** post-track, pre-master. Every
  file starts at the same sample and ends at the same sample. Muted portions
  are silent. Sum the floating-point stems and apply the master level once
  to reproduce the mix, up to float accumulation order.
- **MIDI Type 1:** a conductor track plus all note tracks, or the selected
  one. Notes retain attack velocity, placement repeats and arrangement trims.
  Drums use channel 10, bass 1, lead 2. Mutes are ignored intentionally:
  this is note interchange, not a mix. Clock resolution is 960 PPQ.
  Every meter marker is exported, with the current meter and tempo restored
  at the beginning of a slice. Linear BPM ramps are converted to stepped tempo
  events using an integrated, adaptive approximation. No audio, plug-ins,
  program changes, mixer data, or channel-wide approximations of slides.

All ranges are half-open in arrangement time. **Custom bars** includes the
chosen last bar, even when shortened by a marker. A note already sounding
at the beginning of a WAV slice retains its phase. In MIDI the note restarts
at time zero with its remaining duration. The end cuts off all voices:
there is no hidden tail or extra frame.

Format references: [Microsoft WAVEFORMATEX](https://learn.microsoft.com/en-us/windows/win32/api/mmreg/ns-mmreg-waveformatex)
and [Standard MIDI Files](https://midi.org/standard-midi-files).
