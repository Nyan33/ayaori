# Ayaori · Architecture

**Design proposal, not an implementation inventory.** Ayaori is an offline DAW for Linux, Android and Windows. The first useful session is eight bars of drums, bass and lead. A musician should be able to start it on a phone, finish it on a laptop and render it without installing a plug-in.

## One session, two editing surfaces

The Arrangement places clips on tracks. Opening a clip reveals its Piano Roll without stopping playback. Draw to audition, drag to move, pull the edge to change length, and paint velocity below the grid. Ghost notes show other tracks at the same song time; they cannot intercept a selection.

Desktop favors keyboard shortcuts and precise pointer edits. On a phone, open the editor full-screen with transport and snap within reach; on a tablet, keep the arrangement visible when space allows. One finger edits, two pan or zoom. A second touch cancels an uncommitted drawing gesture before navigation. Never require hover or right-click.

Use a matte graphite grid, clear bar lines and amber focus. Reserve physical depth for knobs, meters and faders. Bake lighting and materials in Blender; draw changing indicators in 2D. No runtime 3D dependency by default.

## Current Studio boundary

[Android builds](docs/ANDROID.md) cross-compile this same core with
`AYAORI_CORE_ONLY`. The independent Live Keys experiment is not an
Android port of Studio. The [ABI 1 chip host](native/README.md) also
reuses the core but builds separately. Studio hosts a
[bounded ABI 2 instrument subset](desktop/AYPLUG.md) using the
[standalone SDK](https://github.com/Nyan33/ayaori-plugin-sdk). Discovery
reads metadata only. A trusted processor runs **in-process**, rendering
to an immutable sparse print on a worker; an independently approved
companion editor lives on the UI thread. The core only stores portable
state and reads sample blocks. No installed plug-ins or SDK are needed
to read a project. This is separate from the optional VST3 process.

Piano Roll and live AYPLUG notes use a separate instance of the approved
ABI 2 instrument. The control thread prepares its state, pins media and
publishes up to 64 ordered events to one audio reader. The callback
processes bounded blocks with the SDK's real-time `process` and `reset`
operations. A hazard slot protects the active instance during a pull;
the control thread reclaims retired instances. A stop or full queue
revokes the preview without affecting the scheduled performance.

`-DAYAORI_DESKTOP=ON` selects a Qt Widgets test host; it is not the proposed
Qt Quick Android client. The widget tree is disposable: clip, placement,
mix, meter and embedded sample data belong to Song and use one History.
[Wire versions](desktop/FORMAT.md) separate Studio-only, devices-only and
mixed sessions. A bus owns up to 16 serial slots keyed by stable local IDs.
Instruments are independent of the stereo processor catalog. Bypass skips
one processor; host Mix blends that slot's input with its processed output.
A latency-reporting effect cannot be registered without delay compensation.
Per-machine options, pinned folders and gesture state stay out of the song.

Studio starts with `Song::blank()`; the three-track example is an
explicit file-menu action. Up to 16 instrument slots retain stable indices
across deletion. The active set, rather than a dense prefix, drives the
playlist, mixer, monitor and exporters. Master retains index 16 and is
always processed last. Up to four optional [group buses](desktop/MIXER.md)
follow it in storage only. The player validates and sorts the directed graph
off-thread and preallocates shared delay lines with a read head per send
to align parallel paths. The callback never sorts the graph.
The legacy three-track formats still map their fourth bus to Master.
The scale guide belongs to the project, but note highlighting, gestures,
scroll position and the open editor never change stored pitch implicitly.

Schema 10 stores loop boundaries separately from pattern repetition.
Non-overlapping automation clips may share a parameter. A clip's display
row is distinct from its target owner, so moving a clip never retargets
the control. Project loading maps schemas 1–9 to the original full-range
automation and inactive extra slots; see [wire versions](desktop/FORMAT.md).

Studio's sidebar, Add Instrument, Add FX and Replace share a catalog and
role-filtered views. Discovery is a cancellable worker that inspects names,
RIFF headers and bounded manifests. The UI applies only the latest request.
No native module is imported, linked or executed during discovery. Empty
scans yield an empty inventory. Only supported, declared plug-in classes
appear in the instrument/effect lists. Files, MIDI routing, mixer tools and
legacy project renderers never supply fallback rows. Unclassified VST3
bundles require an explicit choice and confirmation before worker checks.
Decode tickets are independent per track; a project switch cancels every
ticket. Actual sound data, unlike search paths, belongs to the project.

Kinu stores its validated patch on the instrument. Plan construction makes
a bounded 24-lane schedule per enabled instance and primes the common
harmonic tables before audio runs. Notes use integrated phase for slides;
filter, envelopes and oscillator morph are evaluated from note age and
the project clock. Eight sparse per-track targets, including four macros,
compile to per-tick segments only when used. A WAV is decoded outside the
callback. Each oscillator holds its own immutable recording and region.
Macro, key and velocity can set sample start at note-on, while continuous
routes update independently. An instrument owns eight serial insert slots
after voice summation and before the independent mixer chain. Portable
preset loading does not replace mixer inserts or project automation.
The same offline and live signal path runs without Qt widgets or a worker.
See [Kinu design decisions](desktop/KINU-DESIGN.md).

The [Project browser](docs/PROJECTS.md) separates reusable sources from
arrangement placements. Song owns detached material and linked pattern
identity. Qt edits a validated snapshot and commits one undoable change.
The core codecs store no machine-specific registry. Studio resolves
content-addressed media, approved links and project-local presets on the
control side. The backup worker takes a stable snapshot; its completion
cannot mark a newer document saved. Missing media and processors are
reported explicitly, never used to authorize code.

A scheduled audio clip is a track source, not a held MIDI note. The
region retains the original immutable WAV and a half-open cut. The
independent sampler and additional clips may share the same recording;
the interchange layer deduplicates shared PCM or stores a validated recording
reference in a folder project. The control side prepares an
absolute-frame schedule and stereo-linked overlap alignment for Stretch.
The optional Vocal mode estimates a shared spectral envelope before
stretching. Its derived buffer is not project data. Playback uses the
same bounded samples as the dry preview and offline render; mixer playback
and export apply the same routing and effects. No analysis or decoding
runs in the audio callback. See [recorded audio](desktop/PLAYLIST.md#edit-recorded-audio).


A lane is ordered by onset, longer clip first at a tie, then by stored
index. The control thread resolves overlapping spans and compiles sparse
active sets (release before attack). A seek finds its first set by binary
search. The mixer visits only active clips in fixed-size chunks, then
applies a single track chain. The editor uses the same gain map on both
waveform peaks and handles. Automatic overlaps attenuate the earlier blend,
not just its last placement. An insert entirely inside a longer recording
uses quarter-length ramps and returns to the bed. The default complementary
ramps preserve unity for identical input, including a third overlap.
An intentionally unpaired or manually pinned edge can change summed gain.
See [fades and crossfades](desktop/PLAYLIST.md#fades-and-crossfades).

[Portable user data](portable/README.md) is a host-side file operation,
not part of the engine, project schema or audio callback. Only an explicit
save creates a file. The editor derives its destination from the application
or verified external package, never from project or preset content.

Playback pulls an immutable plan with an audio-thread-owned Player through a
single-producer/single-consumer mailbox. Both are prepared off the callback.
Compatible live revisions transfer effect memories by bus, ID and type before
retiring the old snapshot. Pause retains tails; rewind, loop and explicit
seeks reset them. The analyzer reads post-insert taps from the player, never a
parallel dry render. The slot meters use a bounded SPSC queue. The UI collects retired objects and replaces unconsumed edits.
If a retired plan is awaiting collection the audio side keeps its current
plan. The Qt stream retains incomplete stereo frames across byte reads.
The mixer observes bounded analysis blocks; it can drop a display update,
not an audio frame. The UI owns FFT, painting and widget teardown. Exports
run against a snapshot, off the audio callback, and share the placement
visitor and musical clock. See [interchange](desktop/EXPORT.md).

The desktop touch preference changes layout, not the edit model. A single
finger uses the same note transaction as a pointer. A second finger cancels
that draft and controls a pitch-centred viewport until all contacts lift.
A cancelled touch never commits. The file list independently accepts kinetic
scrolling. Hardware touch, tablet audio routes and Android lifecycle tests
are outstanding.

### Optional desktop VST3 worker experiment

`AYAORI_VST3_SDK` builds an independent process for explicitly trusted
local VST3 bundles. Neither project loading nor folder scans activate plugins.
Track bindings store class ID, a binary fingerprint and bounded processor
state, not an absolute machine path. Cached dry instrument and wet insert
audio are immutable; the real-time callback never calls VST3, blocks on
IPC, or spawns processes. Missing/stale caches cannot silently appear
as valid audio exports. See [the fixture and limitations](experiments/vst3-host/README.md).

Opt-in typing-key monitoring uses a **different** long-lived instance.
Only the selected, explicitly linked instrument's class, digest and bounded
state are forwarded in a temporary project. The child restores after
activation and before starting realtime processing. Ordered AYK1 requests
and numbered 256-frame stereo replies travel over private local pipes; the
binary protocol targets little-endian hosts. This is fault isolation, not
a permissions sandbox.

The UI enqueues at most 128 note changes. Overflow revokes the whole session
rather than losing Note Off. An IPC thread owns QProcess, validates replies,
and feeds a fixed single-producer/single-consumer queue. Only the audio pull
can advance its partial read cursor. Missing frames contribute silence;
a session token invalidates queued audio immediately on stop. The consumer
counts short pulls during held notes and drops packets older than the
look-ahead allowance using its frame clock. Look-ahead covers the larger
of the requested buffer and the largest observed device read (up to 4096
frames), plus two packets. Reopening the device resets the observation.
The monitor applies static track
gain, balance, mute and master gain and mixes after the normal player like
an audition cue. It does not run the insert chain again or enter exports.

## Ownership and data flow

| Boundary | Responsibility |
| --- | --- |
| Qt 6 Quick / QML | Adaptive layouts, input, menus and accessibility. A custom Qt Quick scene-graph item batches visible notes and grid lines rather than creating a widget per note. |
| C++20 session controller | Sole writer of the editable document. Accepts commands, groups undo operations and publishes read-only views. |
| C++20 render engine | Schedules events and mixes instruments and effects into stereo buffers. No Qt, file system or device dependency. |
| Platform adapters | CMake targets for miniaudio on Linux/Windows and Oboe on Android. Negotiate the actual stream format and handle interruptions outside the callback. |
| Workers | Compile playback snapshots, load assets, write projects and run offline exports. Optional plug-in hosts live in separate processes. |

CMake is the proposed build system. A Rust implementation of an isolated component remains an option if a measured benefit justifies the extra toolchain and ABI. Review Qt module selection, linkage and distribution terms before shipping. Ayaori is licensed under the GNU General Public License, version 3 only (GPL-3.0-only); see [LICENSE](LICENSE). Third-party dependencies and assets retain their own licenses.

## Portable document

Start with a versioned JSON manifest and project-relative assets. Persist stable IDs, not pointers, device names or absolute paths.

- **Project:** schema version, ticks per quarter note (initially 960), tempo, meter, tracks and clips. Start with fixed tempo and meter.
- **Track:** instrument state, gain, pan, mute and ordered placements. A placement references a clip and specifies song start, source offset and duration in ticks.
- **Clip:** length and notes with ID, local start, positive duration, MIDI pitch and velocity. Duplicate creates fresh clip and note IDs. Repetition within one placement may reuse its source. Linked duplicates require a separate explicit command.
- **Assets and devices:** identify assets by relative path and digest. Preserve an unavailable device's identifier and opaque state; show a silent placeholder without discarding its settings.

Validate references and ranges before replacing the open session. Stage new assets first, then replace the manifest atomically where supported. For document providers without atomic replacement, save a new generation and retain the last verified copy. Never overwrite an unknown newer schema.

## Playback contract

The controller submits a revision to a worker. It builds an immutable playback plan and publishes it through a bounded queue. At a block boundary the audio thread adopts a complete plan and returns the previous one for reclamation. If retirement capacity is unavailable, keep playing the current plan. Coalesce pending edits off-thread.

Convert absolute ticks to sample positions from a common origin, never by summing rounded note lengths. Schedule events in half-open blocks `[start, end)` with sample offsets. At a shared pitch and timestamp, release before retriggering. Split at loop boundaries. Stop, seek and interrupted streams must clear held voices. Bound audition events; on overflow request a voice reset rather than losing a note-off.

Offline export runs the same scheduler and DSP on an independent snapshot with fresh instrument state. A worker writes WAV. Live playback neither drives nor waits for export. On Android, rebuild a disconnected stream off-thread and resume only once its new rate and buffers are ready.

## Optional instruments

First prove a small Windows x64 VST3 host outside the app. A Linux-native test uses a Linux build of the instrument. A separate Android ARM64 experiment runs the **Windows** host and plug-in through Wine and Box64. This is a compatibility experiment, not native Android VST3 support.

Prove offline audio and state recall before attempting live IPC. For live use, exchange timestamped events and preallocated audio blocks with sequence numbers. Account for the extra buffering in latency reports. On a missed deadline, silence only that instrument, discard stale replies and count misses. A crashed worker must not block editing or saving. Keep editor-window integration separate from audio processing.

See [Roadmap](ROADMAP.md) for checks and stop conditions.

## Windows proof-of-concept boundary

The prototype in [README](README.md) uses Win32/GDI+ and a polling waveOut adapter for initial Windows tests, not as the planned cross-platform UI. A bounded song compiles on the UI thread; atomic single-slot publication and retirement transfer immutable plans. Each tone has a fixed half-open interval and a waveform determined by absolute sample age, so seek and loop do not retain hidden voice state. The headless core and project codec have no GUI or device dependency. Export uses a separate snapshot and worker. The v1 manifest fixes track instruments and placement lengths and omits assets, pan and plug-ins; a future extension requires migration.

## Automation increment · schema 2

The builder migrates v1 into an empty automation list. A v2 clip encodes
`[id, target, owner, [[tick, value, hold], ...]]`. Stable parameter IDs are
1 (global tempo, owner 0), 2 (gain) and 3 (mute), with track IDs 1–3 for
the latter two. Track layout was fixed in this historical slice. Unknown targets are
rejected rather than silently lost. Each address has at most one independent
full-song clip in v2. Schema 10 adds disjoint ranges and placement rows.

For a linear tempo ramp the integrator accumulates the integral of seconds
per tick from the start of each segment. Only absolute sample boundaries
are rounded. With no tempo automation, the renderer uses the original
constant-tempo conversion. Gain and mute compile into bounded, per-tick
linear sample coefficients only on affected tracks. Both offline and live
renderers share this immutable plan. Playhead and seek commands use ticks;
the audio worker converts them through its current tempo map.

A double-click on a clip dispatches the same transactional editor for all
targets. On a future Android front end double-tap dispatches that action
after ruling out multi-touch navigation; long press replaces right-click.
No mobile UI is implemented here. F7 and F9 are desktop layout switches.
