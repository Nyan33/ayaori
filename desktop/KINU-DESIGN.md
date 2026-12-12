# Kinu — sample and insert workflow

## Design references

The reference is the sound design task, not a skin, product name, patch
or sample library. The following are observations from **published
documentation and diagrams**, not conclusions from running another synth.

- Xfer's [oscillator overview](https://xferrecords.com/web-manual/serum-2/exploring-sound-design-in-serum)
  distinguishes single-sample playback, multisampling, granular playback,
  spectral resynthesis and table scanning. Changing source inside one
  oscillator is more useful than detaching a track instrument. The
  [conversion article](https://support.xferrecords.com/article/59-converting-samples-to-wavetables)
  describes an additional analysis step: a sample player is *not* an
  importer of new wavetables. Kinu keeps the sample when you switch back
  to a table and does not claim to perform that conversion.
- Xfer's [root-key article](https://support.xferrecords.com/article/57-automatic-sample-root-note-mapping)
  and [pitch tracking](https://xferrecords.com/web-manual/serum-2/enabling-pitch-tracking)
  suggest an editable starting point from the file name, not a black-box
  pitch estimate. Kinu uses Ayaori's note numbering (MIDI 60 is **C4**);
  a different DAW may label that same key C3.
- [Xfer’s diagram, p. 8](https://static.xferrecords.com/Serum%202%20What%27s%20New.pdf#page=8)
  and [FL Studio’s sampler](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/chansettings_sampler.htm)
  distinguish playback boundaries from the loop region. A musician should be
  able to leave the transient intact, loop only the body, and make the join
  less conspicuous. [Live](https://www.ableton.com/en/live-manual/12/live-instrument-reference/)
  notes that even a zero crossing on one channel can click on the other.
  Kinu uses a bounded stereo overlap, not a destructive edit to the source.
- [Bitwig's sampler](https://www.bitwig.com/userguide/latest/synth/) treats
  tracking, root, play region, loop region and crossfade as independent.
  Kinu uses the same units on its two oscillators. Start offset is applied
  on note-on; changing it should select the next attack rather than scrubbing
  an already playing note into a click.
- [Xfer's controls](https://xferrecords.com/web-manual/serum-2/using-knobs-and-sliders)
  and [matrix, pp. 14–15](https://static.xferrecords.com/Serum%202%20What%27s%20New.pdf#page=14)
  separate assignment from manual value. Use a short list of actual
  source → signed amount → destination routes. Keep a route while bypassing
  it. A shared macro should measurably change more than one parameter.
- [Filter and oscillator routing](https://xferrecords.com/web-manual/serum-2/routing-an-oscillator-or-filter)
  and [rack and mixer, pp. 11, 16](https://static.xferrecords.com/Serum%202%20What%27s%20New.pdf#page=11)
  distinguish instrument effects from track effects. A preset can then
  move between channels without overwriting the destination’s mixer.
  Kinu starts with one serial stereo chain after voice summation, not
  independent send busses or multiband splits.
- [Embedding content](https://xferrecords.com/web-manual/serum-2/embedding-content-when-saving-a-preset)
  addresses a common portability problem. Here a portable patch must
  reopen from its own audio content with the source WAV absent.

## Acceptance path

Drop a local WAV on A and keep a wavetable on B. Play two pitches and
change tracking. Keep the attack outside the loop, move a marker and undo.
Map a macro to sample start and a periodic source to cutoff. Rearrange
instrument effects without moving the mixer’s inserts. Save the patch,
remove the source file, load on a different track and compare a controlled
render. Reopen a project and compare the playback stream to File → Export.

A third oscillator, SFZ key/velocity zones, slicing, granular and spectral
engines, user-wavetable generation, parallel filtering and multiple FX
busses are separate design problems, not inactive menu options.
