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

Numbers identify layouts; a larger number does not imply a superset. The writer
uses 2 if neither extension is needed, 3 for Studio-only state, 6 for rack or
note expression alone, and 5 for their combination. Without external bindings, a Kinu patch (even when bypassed) selects 7 unless its additional state or macro automation needs 8. A note with nonzero initial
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

A custom SoundFont is stored next to the file as `ayaori-<sha256>.sf2`.
The loader resolves a validated digest, never an arbitrary path. Keep the
companion files with the project. The factory bank is generated internally.
See [device state and limits](../src/devices/README.md#project-files-and-audio).
The Studio manifest limit includes inline audio: 24 MiB for v3/v5/v7; 72 MiB for v8. Device-only
manifests are capped at 512 KiB, legacy v1/v2 at 256 KiB.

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

Committed fixtures cover v1–v4 and v6, including a v3 project written by
Studio before integration and an actual ten-delay project from the rack.
The integration test writes v5, reopens it and verifies note properties, routing
and embedded samples. Previewing a file is not an edit. Loading a WAV is one
edit and turns off SF2 on that track, preserving the previous bank. Enabling
SF2 restores the bank with the embedded sample retained as a fallback.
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
