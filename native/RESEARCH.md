# Two native instruments: sources, constraints and acceptance

Research at 2026-12-12. This is a target and test plan, not a claim that the
hardware was captured or that foreign tracker project formats are supported.

## What makes the instruments useful

* [Dn-FamiTracker's 2A03 instrument](https://github.com/Dn-Programming-Core-Management/Dn-FamiTracker/blob/main/Source/Instrument2A03.cpp)
  assigns DPCM pitch and loop to keys. Provide genuine sample bytes, a rate
  index and looping, not an oscillator made to sound like a sample.
* [Furnace's macro editor](https://github.com/tildearrow/furnace/blob/master/doc/4-instrument/README.md#macros)
  distinguishes macro speed and sequence length. Give the player independent
  restart on every note, step pitch/level and a loop region without retriggering
  envelopes. See [NES](https://github.com/tildearrow/furnace/blob/master/doc/7-systems/nes.md),
  [OPN](https://github.com/tildearrow/furnace/blob/master/doc/4-instrument/fm-opn.md),
  [YM2612](https://github.com/tildearrow/furnace/blob/master/doc/7-systems/ym2612.md)
  and [PSG](https://github.com/tildearrow/furnace/blob/master/doc/7-systems/sms.md).
* [DefleMask](https://www.deflemask.com/) separates instrument editing, channels
  and pattern order. In Ayaori the song is already the pattern sequencer. An
  instrument should expose one channel per physical voice, macros, raw chip
  writes and a playable keyboard, not another arranger.
* Arpeggios and duration-based glides are different: one is stepped; the other
  travels in semitones, updates only the identified voice and keeps its gate.
  Timer quantisation is audible. Test solo and a stationary second voice.

## Bounded hardware

* **Nessie.** Original CPU-cycle APU audio model. Reference the independent
  [Mesen2 APU](https://github.com/SourMesen/Mesen2/tree/master/Core/NES/APU),
  [mixer](https://github.com/SourMesen/Mesen2/blob/master/Core/NES/NesSoundMixer.cpp)
  and [GME oscillators](https://github.com/libgme/game-music-emu/blob/master/gme/Nes_Oscs.cpp).
  Two different pulse sweep negations, duty sequences, triangle linear counter,
  two noise taps, DMC 7-bit output and address, length, envelope and region
  tables. Pulse fundamental = CPU / (16 × (period + 1)), triangle has 32
  steps. Test NTSC 7457/14913/22371/29829, PAL 8313/16627/24939/33253 CPU
  cycles for four-step frame updates, and nonlinear pulse and TND mixing.
  Not a CPU/ROM emulator: do not claim DMA/CPU races or cartridge expansion audio.
* **Ginny.** Use [Nuked OPN2 source at 335747d](https://github.com/nukeykt/Nuked-OPN2/tree/335747d78cb0abbc3b55b004e62dad9763140115)
  with real port/clock timing, not a six-voice sine approximation. An OPN2
  internal tick takes six FM input clocks; a complete scan takes 24 ticks.
  Test operator order, eight algorithms, timers, LFO, key and panning, DAC
  replacing FM channel six, and the two output revisions independently. The
  [MD PSG variant](https://github.com/mamedev/mame/blob/master/src/devices/sound/sn76496.cpp)
  uses a 16-bit LFSR (taps 15/12, or 0/3 when mirrored), three 10-bit tone
  counters and one noise channel, including a rate tied to tone 3. No CD,
  32X, copyrighted sound bank, console firmware or cartridge.
* Use synthetic register traces and newly authored samples only. Check periods,
  RMS, release/stop, reset, deterministic PCM across block partitions and
  allocation instrumentation. A passing test is not a hardware comparison.

## Licensing boundary

No tracker, GME, Mesen or MAME code/assets are linked or copied. This SDK,
its host, Qt editor, documentation and original art are GPL-3.0-only.
First-party DSP, tests and built-in patch code in the separate instrument
projects are AGPL-3.0-only. [GPLv3 §13](https://spdx.org/licenses/GPL-3.0-only.html)
and [AGPLv3 §13](https://spdx.org/licenses/AGPL-3.0-only.html) explicitly
allow this combination. The GPL parts remain GPL; the AGPL network-source
provision applies to the combination as specified in those sections.

The sole core vendored by Ginny, Nuked OPN2, grants LGPL-2.1-or-later
in both source headers. Select LGPLv3 for the combination. Deliver all
matching sources, notices and scripts for modification and relinking per
[LGPLv3 §4(d)(0)](https://spdx.org/licenses/LGPL-3.0-or-later.html).
Do not prevent replacement of the library, debugging such modifications
or installation where installation information is required. See Ginny's
NOTICE and RELINK.md for versions, checksums and build instructions. No
runtime downloads. No ROMs, third-party sound banks or embedded font files.
