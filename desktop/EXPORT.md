# File → Export audio or MIDI

Studio takes one immutable snapshot, renders outside the device callback,
then publishes the completed output. Cancel or a write failure leaves the
previous file intact. An existing stems folder is never merged or replaced.
A filename without a directory is relative to the project folder (Music,
or the home folder if unavailable, for an unsaved project).

Choose **Audio** in the top-right selector. Each format has its own
illuminated ON/OFF key; enable one or several, then use the arrow beside
a key to collapse the controls without clearing them. **MIDI · Type 1**
is a separate choice. Returning to Audio preserves the current settings.
Tab to a switch and use Space to toggle it. At smaller sizes, scroll the
body of the sheet; the summary and actions remain in reach.

All enabled audio outputs share one source pass. The summary shows
duration, output count, and the uncompressed WAV size if selected. The
read-only folder field can be copied. The list below it shows the exact
filenames, including which existing files would be replaced. A known
audio or MIDI suffix is swapped rather than appended (e.g. `Night.v2.wav`
also produces `Night.v2.flac`); other dotted suffixes are kept.

Existing files need explicit confirmation. Studio checks them again
before publication. If a file changes, choose a different name or review
the updated destination and retry. A failed encoder names its file in the
sheet. Audio is staged beside the destination, so allow free space for the
whole batch **in addition to** the previous outputs. Cancel is available
during rendering; the final rename step is not interruptible. If an external
change prevents rollback during that step, the error shows where Studio
kept the recovery files.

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

## Project → Project Info (F11)

All entries are optional. Artist(s) is one line. Enter a date or just
a year, and optionally track/disc numbers and totals. Clear a number by
stepping down to **—**. Drop a local cover on the sheet or choose one.
JPEG is offered only if the current Qt installation has a JPEG reader.
Studio stores a portable PNG; a rejected replacement keeps your old cover.
**Remove cover** clears it. Notes are private to the project, not audio tags.

The first populated field turns on **Show on open**. An explicit off
persists across edits. On reopening a populated project the compact
Project Info card is nonmodal; close or edit it without blocking Studio.
Saving the sheet is one undoable edit, and Cancel leaves the song intact.

**Include metadata** defaults on when a public tag or cover exists. Turn it
off for an untagged job, including all its stems. Blank fields never
inherit the filename. A notes-only session exports without tags.
Removing artwork affects subsequent exports, not previously saved files.

Studio embeds the normalized cover, not the source path, EXIF or image
comments. Import PNG or supported JPEG files up to 32 MiB, 16 megapixels
and 8192 pixels per side. The stored PNG is at most 2048 pixels per side
and 6 MiB. Tags are at most 1 KiB each, project notes 32 KiB in UTF-8.
Older Studio readers reject the optional v17 Project Info section rather
than discarding it. With no information or explicit card preference,
Studio writes the original project layout.

## Local encoders (desktop)

The core has **no codec dependency**. All builds include PCM WAV/RF64 and
Type 1 MIDI. The packaged Windows x64 build also includes local, replaceable
FLAC, MP3 and Ogg Opus encoders. Keep the whole `codecs/` folder next to
the EXE. For licensing, sources and rebuilding, see [THIRD_PARTY.md](THIRD_PARTY.md).
Unpackaged and Linux builds need trusted, compatible libraries for compressed
output. Never copy binaries from a project or from an unverified source. Studio
does not run a shell command, search PATH, install software, upload the song
or use an online conversion service.

Only the following regular files in the executable's own `codecs/` directory
are probed. Their runtime dependencies must be available to the OS loader.
A missing or incompatible library disables just its output. Reopen Export
to inspect local availability again. See the upstream projects for their
code, licensing and accompanying dependencies:

| Codec | Windows file | Linux file | Interface |
|---|---|---|---|
| FLAC | libFLAC.dll | libFLAC.so.14 | [libFLAC stream encoder](https://xiph.org/flac/api/group__flac__stream__encoder.html), BSD-3-Clause |
| MP3 | libmp3lame.dll | libmp3lame.so.0 | [LAME](https://lame.sourceforge.io/), LGPL |
| Ogg Opus | libopusenc.dll | libopusenc.so.0 | [libopusenc](https://opus-codec.org/docs/libopusenc-0.2/group__encoding.html) and libopus, BSD-3-Clause |

WAV and FLAC accept 44.1/48/96 kHz and use the exact same integer sample
conversion at matching bit depths. Ogg Opus playback is 48 kHz; libopusenc
resamples if needed. LAME converts 96 kHz to 48 kHz. CBR is constant bitrate;
ABR targets the selected average. The input timeline and range do not change.
WAV/RF64 has an optional trailing ID3v2.4 chunk. Its size, alignment and
artwork count toward the RIFF limit. Some WAV readers ignore tags and/or
pictures; prefer FLAC for portable lossless metadata. MP3 stores ID3v2.4,
FLAC stores Vorbis comments and a native picture, and Ogg Opus stores
OpusTags and METADATA_BLOCK_PICTURE. Each embeds the normalized front cover.
These are metadata fields only; there is no music-distribution integration.
