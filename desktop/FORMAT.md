# Project interchange

| Wire schema | Reader / writer policy |
|---|---|
| 1 | Original prototype, read and upgrade without changing note IDs. |
| 2 | Shared portable project with automation. Still written when no newer state is needed. |
| 3 | Studio workspace extensions, described below. Owned by feature/ayaori-interface. |
| 4 | Reserved for feature/builtin-devices. Not read or overwritten by this branch. |
| 5 | Reserved for a future integration reader/writer. No promise of combined device support here. |

Two feature builds can exchange v2 files. If either writes its own extension, keep the
original and open it only in a compatible build. Unsupported versions are rejected;
Save refuses to overwrite a file it cannot validate. An eventual integration must read
1–4 with separate schema branches, not reinterpret 3 as 4 or silently drop either block.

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

The v1 and v2 fixtures are committed, including a stepped tempo change in v2.
The Qt app uses the same Qt-free Song, History, clock, render and project codec as the
reference host. Previewing files is not an edit. Loading a sample is one undo step.
