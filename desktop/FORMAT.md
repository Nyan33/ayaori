# Project interchange

| Wire schema | Reader / writer policy |
|---|---|
| 1 | Original prototype, read and upgrade without changing note IDs. |
| 2 | Shared portable project with automation. Still written when no newer state is needed. |
| 3 | Studio workspace extensions: embedded WAVs, placements, balance and meters. |
| 4 | Fixed built-in rack. Import enabled and customized processors in their original order, including disabled customizations. Ignore only untouched bypass placeholders. Migrate to 6 on save. |
| 5 | Combination: the complete schema 3 payload, then the schema 6 rack and optional note-expression rows. |
| 6 | Device-only extension of 2. Three instruments, four ordered chains and optional note expression. |
| 7 | Kinu: the Studio payload, ordered rack with patch rows, and optional note expression. |
| 8 | Kinu layers, modulation matrix, in-patch FX and macro automation. |
| 9 | Studio with external VST3 bindings. The nested `rackSchema` is 6 without Kinu, 8 with Kinu. |
| 10 | Studio with a playlist, up to 16 instrument tracks and a separate Master. |
| 11 | Movable A/B placements, variable song and loop bounds, and distant automation and meter markers. |
| 12 | Layout 11 plus MIDI Out port and independent Neptunia slot state. |
| 13 | Layout 12 plus per-insert Neptunia tonic and scale. |
| 14 | Long or dense piano sources and an expanded MIDI register, using the existing rack schema. |
| 15 | One or more external ABI 2 instruments, alongside the full piano range and existing rack. |
| 16 | Routing graph, submix chains and independent Master pan; the ayplug array may be empty. |
| 17 | Wide song layout plus nonempty, ordered extensions. Nondefault note groups, standalone slides, bound automation, audio clips, project folders and retained sources use this layout. |
| 18 | Same layout as 17, including an empty extensions object if necessary; used for note/slide timing finer than a sixteenth, a bent automation segment or non-contiguous FX slots. |
| 19 | Extends 18 with an explicit `playlist.loopEnabled` flag if playback activation cannot be inferred from the range. |

Automation keys in schemas 18 and 19, including retained clips under projectAssets,
are `[tick,value,hold,tension]`. Earlier schemas omit tension, which defaults
to zero. Tension is an integer from −100 (late) to +100 (early), zero on
held segments and the last key. For normalized segment time u and k equal
to 0.04 times the absolute tension, late progression is u/(1+k(1−u)),
early progression is u(1+k)/(1+ku). The clock and MIDI tempo writer use
the same at-most-48 linear steps per bent ramp. Earlier readers must not
silently flatten a bent segment. A sparse FX chain appends a final
`{"slotMask":bits}` item to its ordered effects, with one bit per occupied
row (bit 0 = first slot). Dense chains omit it. The bit count must equal the
number of effects. Removing the last v18 feature allows the older wire again.

A non-default routing graph, including a change to Master pan alone,
selects rack schema 16. The first 16 chains still belong to track slots;
chain 16 (zero based) is Master, and 17–20 are the optional submixes.
After the Kinu layers, `groups` stores four rows
`[name, gain, mute, pinned, pan]` with default values
`["",100,false,false,50]`. An empty name reserves an unused slot, which
must have its default settings, an empty chain and the default output.
`masterPan` ranges from 0 to 100 and defaults to 50. `outputs` stores 21
post-fader destination masks in chain order. Bit 0 sends to Master; bits
1–4 select the four group slots. Zero means no output. Master itself
must have mask zero. Unknown bits, links to absent groups and all cycles
are rejected. Earlier racks load with every source routed directly to
Master and all groups unused. They need no upgrade until these defaults
change. See [the mixer walkthrough](MIXER.md).

Each internal sender stores its own port (1–256); zero identifies an ordinary
instrument. Each Neptunia insert stores its input port, transpose and formant
in cents, correction in percent, Speed/Glide in milliseconds, Auto and
bypass. A saved song stores the controls, not detected pitch, held MIDI gates
or latency history. Save a copy before editing with a newer version.

The old Chromatic switch remains the Auto flag in the same position. A
schema 12 reader in this build supplies C and Chromatic by default. In
schema 13, each Neptunia row appends two integers after the port: tonic
(C=0 through B=11) and scale (Chromatic=0, Major=1, Natural Minor=2,
Harmonic Minor=3). The outer schema and rackSchema must match for both 12
and 13. A nondefault selection survives a bypassed insert, Auto off or
Chromatic ignoring the tonic. An older reader refuses to open or overwrite
a newer project rather than discarding its key.

Numbers identify layouts; a larger number does not imply a superset. The writer
uses 13 if any insert stores a nonzero tonic or scale. Otherwise it uses
12 when the rack contains MIDI Out or Neptunia. It uses 11 for the
dynamic arrangement features below, including **Follow last
clip** on a new Studio project. Without them it uses 10 for playlist state:
a change to the original three active slots, a custom track name or explicit
generator, a non-default loop range or scale, or an automation clip with a
custom range or row. Otherwise it uses 9 for
external bindings, 7 for a Kinu patch (even when bypassed) or 8 if its layers,
FX or macro automation need it. Older songs retain the original choices:
2 for a dry session, 3 for Studio-only state, 6 for rack or note expression
alone and 5 for their combination. A note with nonzero initial
pitch trim or pan is a device extension even without a slide. A session must
pass full validation before it can replace the open one. Unknown layouts,
unsupported catalog keys and missing bank files do not silently become dry
tracks. Save As is recommended when exchanging files with older builds.

Schema 9 stores a `vst3` list and optional `vst3fx` list, ordered by
one-based track number. Each binding includes the processor class ID,
module SHA-256 and up to 256 KiB of processor state, not the plugin
binary, its installation path or a baked audio cache. Effects also store
Mix and bypass. Relink a trusted local copy to render after reopening.
See [VST3 restrictions](../experiments/vst3-host/README.md#build-and-limitations).

A loose project stores a custom SoundFont next to the file as
`ayaori-<sha256>.sf2`. In a project folder, collected banks instead use
`SoundFonts/<sha256>.sf2`.
The loader resolves a validated digest, never an arbitrary path. Keep the
companion files with the project. The factory bank is generated internally.
See [device state and limits](../src/devices/README.md#project-files-and-audio).
The Studio manifest limit includes inline audio: 24 MiB for v3/v5/v7,
72 MiB for v8/v9 and 384 MiB for v10–v15. Device-only manifests are capped at
512 KiB, legacy v1/v2 at 256 KiB.

## Colour groups and independent slides (v17)

An optional extension requires the wide song layout, the playlist and the
`ayplug` array (possibly empty). Keep `rackSchema` at the matching rack
layout: 6, 8, 12, 13 or 16. Schema 16 still requires rack layout 16.
Without extension data the writer chooses the same earlier schema and
bytes as before. A song with only legacy attached slides remains legacy.

Immediately after `playlist`, `extensions` is a nonempty object. Each
known section appears at most once in this order: `noteGroups`,
`automationBindings`, `projectInfo`, `nativeMedia`, `nativeFx`,
`audioClips`, `audioLanes`, `projectStorage`, `projectAssets`. A reader must
reject missing required values, unknown sections and unsupported section
versions, not silently rewrite the file without them.

The first section is `"noteGroups":{"version":1,"notes":[[id,group,target],…]}`.
Only nondefault entries are included. Order them by track, then clip,
then note position **in the file**, not ascending numeric ID or time.
Each row must refer to one existing note exactly once. `group` is 0–15
(shown as 1–16); `target` is 0 or 1. Reject empty sections, orphan or
reordered rows and default rows `[id,0,0]`. Notes without a row are
ordinary attacks in group 1. Colours are not MIDI channels.

A target carries the stored note pitch, duration and, where supported,
level, balance and fine pitch. Level uses the existing velocity field,
0–127 only for level-capable silent targets. Attacks still require 1–127.
Targets never own attached slides and do not count as attacks, keyswitches,
or held voices. They cannot overlap targets of the same colour or an
affected legacy attached slide. New note-ons precede a target at the
same tick, note-offs precede both. The highest held voice in the colour
sets the pitch interval for its chord, preserving note spacing. A target
in a rest is silent. Durations stop at note-off, the end of the source
or a placement boundary. All projections are transient; original notes,
source order and IDs stay intact, with at most 64 bends per held voice.

## Bound automation (v17)

`automationBindings` follows `noteGroups` when both are present. Legacy
automation stays in the original arrays; each new curve uses parameter
1000 (continuous) or 1001 (stepped), owner 0, and a normalized integer
value from 0 to 1,000,000,000. Stepped values must encode a valid position
and use hold segments. Timing, keys and playlist placement still have a
single source of truth.

The accompanying value is `{"version":1,"clips":[…]}`. Require exactly
one row per bound clip, in playlist array order, and omit the section
entirely when there are none. Each row, in order, is:

`[clipId, ownerKind, ownerId, device, instance, effectType, parameterId, orphanId, steps, min, max, initial, name, unit, identity, source]`

- Kind 1 addresses a track (1–16), 2 the Master (0), 3 a submix (1–4).
  Device 1 is the strip, 2 a native insert, 3 an AyPlug instrument, 4 a
  VST3 instrument, 5 a VST3 effect, 6 SoundFont, 7 a retired legacy lane.
  Only native inserts use a positive instance and effect type. Reordering
  a slot never changes its instance. Replacing it always does.
- Parameter IDs are unsigned 32-bit integers. VST3 ID 0 is valid,
  4294967295 is reserved. The identity of an external device is its ID,
  a colon and the processor SHA-256 from the binding. Decoding the project
  never opens an external module or reads its parameter list.
- Steps is an interval count (0 for continuous). Min, max and initial
  are finite IEEE 754 binary64 values as 16 lowercase hex digits each,
  most significant first. The remaining fields are lowercase hex bytes
  of UTF-8 strings, bounded to 192 bytes each (unit: 48). Source is a
  display label, never a lookup path.
- Orphan ID 0 means the destination must exist. On removal, retire all
  clips for that destination together using a former clip ID below
  `nextId`; keep keys and labels but clear their row association. Missing
  curves do not play, even if an identically named device is added again.
  Deleting the anchoring clip does not reactivate the remaining ones.
  Undo restores the original binding. An unchanged plug-in temporarily
  unavailable on disk keeps its binding and may be relinked.

## Native instrument media (v17)

The optional `nativeMedia` section follows `noteGroups` and
`automationBindings` and `projectInfo` when present. Its form is
`{"version":1,"banks":[[track,sha256],…]}`. Require a nonempty array
in strictly increasing, one-based track order. Each track must be active
and already have a native instrument binding. Every digest is exactly
64 lowercase hexadecimal characters. There is at most one bank per track;
different tracks can share a bank. Omit the section when unused.

The digest identifies the exact bank bytes, not a path or approval. For
a document `Song.ayaori`, Studio derives the local store name
`Song.ayaori.media/media/<sha256>.bin`. Save As copies available validated
objects without replacing mismatched ones. Opening the document alone
cannot execute an instrument; the installed processor still needs approval.
A compatible processor binds the exact media **before** restoring its
opaque state. A missing or incorrect bank does not become a fresh patch.

## Downloaded instruments (v15)

Only songs with a native binding use v15. Between `vst3fx` and `playlist`
there is one non-empty `ayplug` array. Rows have this layout:

`[track, id, processorSha256, glide, firstKeyPlusOne, lastKeyPlusOne, stateHex]`

Track numbers start at one and strictly increase. The reverse-domain ID
is at most 127 bytes and the processor hash is 64 lowercase hex digits.
The pitch glide flag is 0 or 1. Both key fields are zero for no command
range; otherwise subtract one from each to recover inclusive MIDI values.
Opaque state contains 1–131,072 bytes encoded as lowercase hex. No
filesystem paths, editor code, artwork, credentials, approvals or audio
prints are serialized. Instruments are not combined with another source
or a VST3 print on the same track. Studio effects remain independent.

Decoding does not load a binary. A missing or unapproved installation
retains these rows and the original notes. For playback and recovery see
[downloaded instruments](AYPLUG.md). Removing every native binding
allows the writer to select the earlier applicable layout again.

## Piano roll (v14)

The writer selects v14 only if a source is longer than 15,360 ticks, contains
more than 256 notes, has a note ending past tick 15,360, or uses a note or
slide target outside MIDI 24–95. A document marked v14 must use at least
one of those extensions. The additional address space is sparse: the writer
stores no rows for empty time. The nested rack keeps its own version (6,
8, 12 or 13), so neither the new piano range nor a pan retunes an insert.

- Each of A and B holds at most 4,096 notes. Each note may have up to 64
  slides. Musical pitches are MIDI 12–107 (C0–B7, C4=60); the original
  sample root-key metadata remains restricted to MIDI 24–95.
- Source length and placement length are distinct, both on the sixteenth
  grid. A source may span up to 7,864,320 ticks. A placement must also
  end within that absolute horizon. The scheduling budget still applies.
- A simple untrimmed, unrepeated placement grows through the newly edited
  note, to a bar edge where possible. Another occupied source on the same
  track, explicit repeats and intentionally trimmed clips are protected.
  Viewport position, pitch scroll and zoom are not part of the song.
- v1–v13 readers in this build still enforce each original limit. A wide
  source cannot be opened by relabelling it as an earlier schema. Use Save
  As on projects shared with earlier versions.

## Arrangement time (v11)

The source, its placement, the song, the playback loop and the export selection
are separate. Time is in **absolute 960 PPQ ticks** unless noted otherwise.
Right edges are exclusive. A meter change starts a new bar, even if it
interrupts the previous one; it does not retime the arrangement.

- Two independent source slots per track, A and B. Through v13 each holds up to
  256 notes in **16 quarter notes** (15,360 local ticks). The original
  `clips[].start` values 0 and 15,360 identify these slots, not the new
  onsets. Moving or repeating a source never clones its notes or changes IDs.
- The optional sorted `placements` rows now have five fields:
  `[track, slot, sourceTicks, playedTicks, onsetCode]`. Slot is 0 or 1.
  Code 0 keeps the slot's original onset; otherwise subtract 1 to obtain
  an explicit absolute tick. Omitting a row retains the original onset
  and a 15,360-tick source and duration. Example: `[2,1,3840,11520,491521]`
  plays B on track 2 from tick 491,520 (bar 129 in 4/4) for three passes of
  its first 3,840 ticks. Each note ends by the next repeat or placement
  edge. Partial last passes are allowed. A and B may appear in either order.
- Occupied placements cannot overlap, except for the original A-at-zero,
  B-at-15,360 layout. There A still masks covered B attacks without restarting
  B's phase. Shortening A reveals the same notes. An empty source contributes
  no duration to the song.
- `playlist` retains the v10 fields below, then adds the required final
  integer `minimumTicks`. Zero follows the last occupied placement or
  automation end. A positive value reserves at least that much time, even
  with no notes, but never trims later content. When both the minimum and
  content are zero, the initial working span is 30,720 ticks. Empty tracks
  and a linked instrument alone do not count as occupied placements.
- Schema 19 adds `playlist.loopEnabled` (0 or 1) only when activation differs from the legacy default. A gray selected range survives saving with Loop off; whole-song looping can stay on without a selection. Versions 1–18 keep their original interpretation and encoding.
- `playlist.cycle` is either `[0,0]` (follow the full song) or a nonempty
  explicit loop. In v11 `[0,30720]` is explicit even if the song grows.
  A loop can lie partly or entirely after the song; it never changes the
  full export. A one-off seek, viewport position and export selection are
  not project edits.

Placement onsets, source and played lengths, automation spans, explicit
loops, minimum length and meter changes use a 240-tick grid. Fine interior
automation points can still be placed between grid lines. The safety bound
is 7,864,320 ticks (8,192 quarter notes, or 2,048 bars of 4/4), not a buffer
allocated in advance. It leaves space for signed sample addresses and
release tails at 60 BPM and 192 kHz. Up to 4,096 meter markers, including
the initial marker, are accepted; the last must start before this bound.

Before expanding repeats the reader and editor check a 384 MiB **scheduling
estimate**, separate from the manifest limit. The calculation charges
played attacks, matching SoundFont layers, synth voices and slide segments,
not empty time. It is not a guarantee of process memory, audio-device
latency, or available storage. A dense arrangement rejected by this check
can be simplified by shortening filled placements, reducing simultaneous
layers or removing slides. The project never silently drops a repeat.

When reading v1–v10 the minimum stays at the original 30,720 ticks.
The old v10 full-span loop `[0,30720]` becomes automatic; shorter loops
remain explicit. Earlier readers' bounds are still enforced on older
layouts. New features require v11; older applications will reject these
files, so use Save As before exchange.

## Playlist and track addresses (v10, retained by v11)

Schemas 1–9 always have **three** active tracks. Reading an old song does
not reserve new IDs or move its insert chains: the fourth wire bus is the
Master, never the first new instrument. Saving an expanded song uses the v9
layout with **16** numbered slots, including gaps. Track numbers, parameter
owners and sample, placement and plug-in addresses are one-based; global
tempo has owner 0. The balance array ends with Master level after all 16
balances. The nested rack has 16 instruments, 17 chains (Master last) and,
for `rackSchema:8`, 16 entries each in `kinu` and `layers`. Both VST3 lists
may be empty. A full song can store 48 PCM recordings: one track sample
and two Kinu layers per slot.

After the VST3 lists, `playlist` contains these keys in order:

- `cycle`: `[first, end]` in absolute ticks. The default is the entire
  arrangement. Like automation spans, this is a nonempty half-open range
  on the 240-tick grid, within 0–30,720 in v10. See v11 above for extended bounds.
- `channels`: 16 rows of `[active, "label", generator]` in slot order.
  Active is 0 or 1. The label is lowercase hex of at most 192 UTF-8 bytes;
  no ASCII control characters. Empty means the default label. Generator 0
  follows the original slot defaults (1 Drums, 2 Bass, others Lead);
  1, 2 and 3 explicitly select Drums, Bass and Lead on any track.
- `clips`: one `[id, first, end, row]` for each entry of `automation`, in
  matching order, up to 256 total. Row 0 means the implicit row; 1–16
  refer to active tracks and do not change the parameter owner. The first
  and last key ticks must match the span boundaries. Spans on the same
  target may touch but never overlap. Playback holds the last key through
  gaps and uses the base value before the first clip.
- `scale`: `[root, mode, snap]` with pitch class 0–11 (C–B), mode 0–15
  (0 chromatic; see [mode IDs](scale.hpp)) and snap 0 or 1. Changing the
  scale never rewrites saved notes.

Inactive rows must be empty and at default settings, including their rack
and mixer. Slots 1–3 keep their reserved A/B clip IDs even when inactive.
Slots 4–16 instead use two zero IDs until activated; adding a track there
consumes two fresh IDs from `nextId`. Removing a track discards its devices
and owned automation, not the IDs or settings of the other tracks. Clips
targeting other parameters on the removed row return to row 0. Removed
extra clip IDs are not reused. Pre-playlist builds cannot open v10 or v11.

## Studio extension (v3)

Version 3 has the v2 fields with an explicit initial meter, then these ordered keys
after automation (no user file paths or external lookups):

- samples: sorted unique [track ID 1–3, root MIDI key 24–95, Hz, channels, base64 PCM16LE].
  RIFF input supports integer PCM 8/16/24/32 and float32, mono/stereo, 8–192 kHz.
  Maximum 16 MiB per input WAV, 30 seconds and 2,880,000 channel samples per slot.
  Project maximum 24 MiB. This is a short sampler, not a streaming audio-track format.
- signatures: sorted [absolute tick, numerator, denominator] changes after tick 0.
  Grid is 240 ticks (sixteenth), numerator 1–32, denominator one of 1, 2, 4, 8, 16.
  A marker begins a new bar, even when it interrupts a partial bar. Tempo stays in
  quarter notes per minute. Neither event positions nor clip lengths change.
- balance: three track balances (0 left, 50 unity, 100 right) then master percentage.
  The stereo balance attenuates only the opposite side. Stems tap post-track,
  pre-master. The default mix is unchanged; no implicit normalization is applied.

- Optional placements: a sparse sorted list of [track ID, slot 0 or 1, source ticks,
  played ticks]. Omitted slots use the original 16-quarter source and duration.
  A can extend into B. It masks B onsets during the overlap but never deletes notes,
  changes B's timing or creates duplicate note data. The previous v3 reader rejects
  files with this extension rather than guessing or silently dropping it.

Committed fixtures cover v1–v10, including a pre-integration Studio song
and a ten-delay rack. The v5/v8/v9 fixtures were written by `40bc489`;
the v9 binding is synthetic and needs no plug-in binary. The
`device_multitrack` test opens v1–v9 fixtures and checks IDs, routing and
audio before and after activating slot 16 and reopening v10. The
`playlist-v10.ayaori` fixture was written by `f6f8fd2` and includes an
A/B overlap, track 16, tempo, gain, Delay and Master processing.
`device_long_song` verifies migration, durable v11 state and range safety.

Previewing a file is not an edit. Loading a WAV is one edit and turns off
SF2 on that track, preserving the previous bank. Enabling SF2 restores the
bank with the embedded sample retained as a fallback.
The older Win32 front end does not play device projects; use AyaoriStudio.

## Kinu extension

After its bus array the rack adds `kinu`: three entries, in track order.
Each is null or a row of bounded integers. At least one row is required.
The row order is Morph A (%), Tune A (semitones), Morph B (%), Tune B
(semitones), Fine B (cents), Blend (%), Attack (ms), Decay (ms), Sustain
(%), Release (ms), Cutoff (Hz), Edge (%), Sweep (semitones), LFO rate
(hundredths of Hz), Depth (%) and Spread (%). Instrument gain and power
remain on the instrument; Kinu and a SoundFont cannot occupy the same slot.

Automation parameters 101–104 address Morph A, Morph B, Blend and Cutoff
respectively. Owner IDs are 1–3. Each target requires a Kinu patch on that
track. Older layouts cannot contain these IDs. Refuse invalid rows before
replacing the current project; never fall back to a silent instrument.
Presets are copied by value; no factory list index or search path is saved.

## Hybrid Kinu extension

After the v7 patch rows, v8 adds `layers` with three entries, in matching
order. A missing patch is null in both arrays. Other entries contain:

- Fine A in cents, followed by two oscillator rows:
  [play sample, follow key, loop, gain, pan, root, first, last, loop in,
  loop out, fade ms, audio]. Audio is null or [Hz, channels, base64 PCM16LE].
  It can be retained while playing the wavetable. Positions count **frames**;
  source and loop ranges exclude their right boundary.
- Four manual macro values (0–100), then eight [source, target, amount,
  enabled] rows. Start reads note-on values. Source and target identifiers
  are stored in `KinuRoute`, not derived from widget indices at load.
- One [next ID, count, …] chain. Each of up to eight slots is
  [ID, effect type, Mix, enabled, p1, p2, p3, p4]. See `kinu_fx.hpp` for
  type-specific units and ranges. Slots use local IDs, never a mixer index.

Macro lanes use target IDs 105–108, owner 1–3. The four v7 targets keep
their existing IDs. A v8 song can contain up to nine short recordings:
three track sources and two oscillators per track. A separate `.kinu`
snapshot is at most 16 MiB and contains only `kinu:1`, instrument level,
one 16-knob row and one layers entry. It never references file paths.
A missing or invalid recording rejects that patch, not just that layer.
`kinu-v7.ayaori` was produced by the unmodified d062941 writer. The
migration test opens it, verifies PCM, adds layers and checks v8 recall.

### Optional external Neptunia pin

A project with an external Neptunia slot includes a version 1 `nativeFx`
extension in the v17 extension object:

```json
{"nativeFx":{"version":1,"effects":[[0,1,"<64 lower-case hex characters>"]]}}
```

Each row identifies one physical mixer bus index and its existing positive
slot ID, followed by the exact DSP SHA-256. The base rack retains the same
Neptunia slot kind and parameter/port/mix/bypass values. Rows must refer to
distinct Neptunia slots, not to another effect, and contain no executable
path or grant. A project without this extension retains the original
built-in behaviour. Use the supporting Studio build to open a project
with an external slot; pre-2.2 hosts do not understand this extension.

## Audio clips (v17 extension)

The optional `audioClips` v1 section follows earlier extension sections.
A non-empty, track-ordered `rows` list contains

- `[track, source, rootKey, first, last]` for a shared or trimmed sampler;
- that row followed by `tick, mode, cents, fit, amount, repeats` inside
  the same brackets for a scheduled audio region, not a MIDI pattern.

`source` points directly to a same-or-earlier track's inline PCM entry in
`samples` (one-based). It is not a path or a reference to a live channel.
Shared tracks keep independent settings and immutable media after deletion,
replacement and undo. Cuts use source frames, right edge excluded; 0 as
the end means EOF. Mode is Stretch (0), Resample (1) or Vocal (2).
Pitch is ±1200 cents. A Vocal row appends its signed ±1200-cent formant
offset after repeats. This field is absent in other modes. Fit stores Original (0, amount 0), Source BPM (1, hundredths),
Beats (2, PPQ ticks) or Seconds (3, milliseconds). Repeats counts complete
passes, including the first. Unsupported sections, duplicate or forward
IDs and malformed/out-of-range regions are rejected before replacing
the open song. Older files without this section retain sampler playback.
Older readers that do not understand the section reject it; they do not
silently load an empty clip track.

## Audio lanes and fades (v17 extension)

The optional `audioLanes` section follows `audioClips`. A project with only
the toggle on can store `{"version":1,"auto":1,"clips":[]}`. Absence means
off, no additional placements and default edges. No derived crossfade,
waveform cache, local path or fade-baked PCM is saved.

- Each `clips` row starts with
  `[track, index, "labelHex", inFrames, inBend, inSmooth, outFrames, outBend, outSmooth`.
  Track is one-based; index 0 annotates the existing scheduled region on
  that track. Omit an unchanged primary. Additional placements are numbered
  1, 2, … without gaps. Rows are ordered by (track, index).
- Labels use at most 192 UTF-8 bytes encoded as lowercase hex. Edge length
  is in 48 kHz reference frames regardless of source or output rate:
  −1 follows project rules, 0 pins a hard cut, 1…393216000 is a manual
  duration. Bend is −100…100; smooth and auto are integers 0 or 1.
- For index 0, close the row here. Otherwise append
  `, rootKey, first, last, tick, mode, cents, fit, amount, repeats, formant, source]`.
  Same units as above; formant is present and must be 0 outside Vocal.
  Source is a reference or a new inline `[rate, channels, "PCM16LE-base64"]`.
  IDs 1…16 refer to existing track samples (including shared samplers),
  then 17 onward to new entries in first appearance order. Missing and
  forward references are rejected.
- At most 256 placements across all tracks, 16 simultaneous regions per
  track. Deduplicated track PCM is bounded to 16 × 2,880,000 channel
  samples. Independent vocal transformations and stretch schedules also
  count towards the existing render budget. The project size cap is unchanged.

## Project folders and the Project browser (v17)

The final two sections are independently optional. Omitting both preserves
the older layout. Readers that do not know a section must reject the file
rather than remove its contents.

- `projectStorage` has the ordered fields `version:1`, `id` (32 lowercase hex
  characters), `backup` and `collect` (each 0 or 1). The project ID is not a
  path or permission to write. Save As allocates a new ID.
- With project storage enabled, a source string in place of inline PCM may
  be `@<sha256>:<identity>:<frames>:<label>`. Each of the first two fields
  contains 64 lowercase hex characters. The first names the original WAV
  bytes; the second distinguishes separate imports. Frame count is positive
  decimal. The last field is an optional leaf name in hex bytes, never a
  directory. The descriptor preserves size, not audio: absent bytes become
  a bounded silent placeholder. Valid inline PCM still decodes as before.
- `projectAssets` v1 orders `links`, `emptyAudio`, `patterns`, `automation`,
  `bindings`, then `audio`. Links pair a one-based A/B slot number
  (`2 * zeroBasedTrack + zeroBasedSlot + 1`) with a shared pattern ID.
  Placements retain their individual note IDs and timing. Empty audio tracks
  use one-based track numbers. Detached patterns retain source length,
  expression and slides. Detached curves keep their targets and keys;
  `bindings` is null when no extended binding is needed. Detached recordings
  preserve region settings and source data. These items do not play until
  placed. For the exact row layouts and validation see
  [project_assets_codec.hpp](../project_assets_codec.hpp).

See [project folders](../docs/PROJECTS.md) for what to copy when exchanging
a song, how external links work and how to recover missing media.

## Project Info (v17)

The optional `projectInfo` section follows `automationBindings` when present.
No Project Info, no change to the older wire. A reader without this section
**must reject it**, not silently drop it on save.

Version 1 has ordered keys: `version:1`, `card` (0 auto, 1 always when
populated, 2 hidden), `tags` (title, artist, album, album artist, genre,
date), `numbers` (track, track total, disc, disc total), `notes` and `png`.
Text and image bytes use the existing lower-case hex wire. Each tag is
single-line UTF-8 ≤1024 bytes. Numbers are 0 (absent) or 1–9999, totals
require and must cover their number. Notes are private to the project,
up to 32 KiB of UTF-8 including LF and tab. A shared, immutable cover is
normalized to noninterlaced truecolor 8-bit RGB/RGBA PNG, ≤2048 pixels
per side and ≤6 MiB, without the source path, EXIF or image text.
The core checks dimensions, allowed chunks and CRCs; the UI decodes pixels.
