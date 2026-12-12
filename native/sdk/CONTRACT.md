# AyPlug ABI 2 reference

## Version boundary

ABI 1 is frozen for the first-party chip instruments. It has no audio input and uses the existing ayaori_plugin(1) entry. Never cast its table to ABI 2, even if sizes happen to match. The ABI 2 symbol is **ayaori_plugin_v2**. It accepts exactly version 2; reject every other request with a null pointer. Other ABI versions or new struct layouts require explicit negotiation, not guessing by product version. The host does not adapt VST or load a project-specified path.

All targets are 64-bit, naturally aligned platform C, 32-bit binary floats, terminated UTF-8 strings. The [C/C++ contract test](tests/layout.h) checks sizes and offsets. The immutable descriptor lives until unload. All reserved fields must be zero. No exceptions, Qt objects or C++ containers cross this boundary. Only the module destroys its own instance. A module remains loaded through its last instance; an owner retires instances off the audio thread.

## Manifest and discovery

A package is a directory named **Target.ayplug**. Its manifest.json is a flat, UTF-8 JSON object, at most 4096 bytes. Example values in [Reed.json](fixtures/Reed.json) and [Trim.json](fixtures/Trim.json) are parser fixtures, not trusted pins. Order and JSON whitespace are immaterial; all 13 properties are mandatory, unique and case sensitive. No additional properties in this revision.

| Fields | Rules |
| --- | --- |
| format, abi | String ayplug, integer 2 |
| id | At least three dot-separated lower-case ASCII segments; each starts with a letter, continues with letters/digits/hyphens, never ends with a hyphen. Maximum 127 bytes. |
| name, vendor | Single-line printable UTF-8, 1–96 bytes. The CMake writer uses a narrower ASCII build alphabet. |
| version | String of three decimal integers, each 0–65535 without leading zeroes. Not the ABI or preset version. |
| role, inputs, outputs | instrument: 0 and 2. effect: 2 and 2. Numbers, not strings. |
| midi | Boolean; either role may accept or decline note messages. |
| target | linux-x86_64, linux-arm64, windows-x86_64 or android-arm64. |
| module | Exactly Target.so or Target.dll on Windows. The basename matches the directory stem, starts with an ASCII letter, uses only letters, digits, underscore and hyphen, up to 63 characters. No relative paths. |
| sha256 | Exactly 64 lowercase hex characters, digest of the module bytes only. |

Use **catalog** on one explicit canonical directory, off-thread. It examines at most 4096 immediate entries, no recursion. It reads a bounded manifest and checks file types; it never hashes, parses or loads module binaries. Show names as plain text, not markup. Status and reason codes distinguish candidates from incompatible, duplicate, malformed and legacy entries. A duplicate ID on one target cannot be auto-selected. ABI 1 labels are only provided for the existing Nessie and Ginny package identities; use their original loader.

**A successful scan is not permission to load.** Supply an explicit canonical local package path and an independent trusted SHA-256 from the build you controlled. The reference loader rechecks the manifest, module digest (maximum 32 MiB), ABI, callbacks, identity and parameter table. Native code can run at library open, before descriptor validation. Use immutable, private build directories free from outside writers; this is not a security sandbox, signature, race-proof deployment mechanism or validator of system dependencies. A hash file supplied by someone else is not trust. Do not automatically load from a catalog, preset, attachment or network location.

## Audio and event contract

- One instance, one owner. Create at 8000–192000 Hz. Only process and reset run on the audio thread. No allocation, release, I/O, UI calls, locks, logging, waits or lazy resource preparation there. All other operations, including serialization, binding and destruction, require exclusive access on a control/worker thread.
- Each block contains 1–256 frames, absolute start position, distinct stereo interleaved binary32 buffers, and 0–256 sorted events. Input is read-only and null only for an instrument. Output is fully overwritten. Validate before mutating state. Return AY_OK on success, AY_INVALID for bad input and AY_BUSY for bounded overload. The host silences a valid distinct output on failure. The reference chain stops until explicitly restarted.
- Each event occurs **before** frame i, where 0 ≤ i < frames. Relative frame offsets restart every block; never round each delta independently. Ties in the reference scheduler use panic, note-off, automation, note-on, glide and then original order. Preflight rejects more than 256 events in any 256-frame window. Use positive gates. The Notes helper translates chronological, complete three-byte MIDI Note On and Off, including velocity-zero Off and FIFO overlap pairing. It rejects non-note messages. It is not a hardware MIDI adapter, SMF parser or CC router.
- AY_ON: MIDI channel 0–15 in lane, unique nonzero placement ID, absolute MIDI pitch 0–127, velocity (0,1]. AY_OFF uses matching lane and ID; releasing a stolen voice must not release its replacement. AY_GLIDE requires both MIDI and GLIDE flags: change just that voice toward the absolute pitch over a positive frame duration without restarting its envelope. Reed interpolates linearly in semitones, carries the move across blocks and omits partials above Nyquist. Other than AY_ON velocity and AY_GLIDE duration, those two fields are zero.
- AY_PARAMETER: lane AY_GLOBAL, stable nonzero ID, finite **plain units** inside the descriptor range. Up to 192 unique global parameters, lanes mask zero. Discrete values must be integral. Only AY_AUTOMATE descriptors accept events; apply an exact step and hold it. Independent sample offsets allow curves to be compiled by the host. A time reset clears voices and tails, not controls. Restore initial automation explicitly when looping.
- AY_PANIC: lane AY_GLOBAL and remaining data fields zero. Clear voices and tails immediately. Raw chip writes, lane masks, macros and the chip-specific editor are ABI 1 features, not ABI 2 features. This revision provides no extra buses, latency compensation, external GUI ABI or cross-process isolation.

## Recall and media

save(instance, NULL, 0) reports 1–131072 bytes. Return zero for insufficient capacity. Failed load, set or bind must preserve prior state. Use an explicit schema, not a memory dump. [aystate_v2.h](../include/aystate_v2.h) demonstrates little-endian tag, version, count and stable ID/value pairs. The host's .aypair envelope records two module IDs, optional bank hashes, opaque settings and an integrity checksum. It cannot authorize binaries. It captures the settings before timed events, not live transport. The host stages a fresh pair before processing.

One optional immutable bank per instance is separate from small state. Use a single-owner project directory on a local filesystem. Import a regular selected file on the dedicated worker. It computes SHA-256, verifies a staged copy and publishes media/<64-lowercase-hex>.bin. The per-bank ceiling is 384 MiB, default project import quota 1 GiB, maximum 4096 files, up to four waiting jobs. Quotas are ceilings, **not** preallocations or promises that a phone can hold a maximum bank. Choose lower limits for limited devices. Files may be shared by digest. No external path is copied into state; a newly opened bank must match the key.

The host hands bind a read-only AyMediaV2. Copy the digest and retain only the data span: the struct pointer itself is call-scoped. Validate format, lengths, regions, PCM and matching state digest in the module. The host owns the data until the next successful bind or instance destruction. A null bank means detach. To reopen: prepare a new inactive instance on a worker, resolve and bind the bank, then load the recorded patch. On failure retain the previous active instance. Any future live graph integration must hand off a complete instance at a block boundary and reclaim the old instance on a worker. The offline example makes no concurrent graph swaps.
