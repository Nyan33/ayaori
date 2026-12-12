# Ayaori · Architecture

**Design proposal, not an implementation inventory.** Ayaori is an offline DAW for Linux, Android and Windows. The first useful session is eight bars of drums, bass and lead. A musician should be able to start it on a phone, finish it on a laptop and render it without installing a plug-in.

## One session, two editing surfaces

The Arrangement places clips on tracks. Opening a clip reveals its Piano Roll without stopping playback. Draw to audition, drag to move, pull the edge to change length, and paint velocity below the grid. Ghost notes show other tracks at the same song time; they cannot intercept a selection.

Desktop favors keyboard shortcuts and precise pointer edits. On a phone, open the editor full-screen with transport and snap within reach; on a tablet, keep the arrangement visible when space allows. One finger edits, two pan or zoom. A second touch cancels an uncommitted drawing gesture before navigation. Never require hover or right-click.

Use a matte graphite grid, clear bar lines and amber focus. Reserve physical depth for knobs, meters and faders. Bake lighting and materials in Blender; draw changing indicators in 2D. No runtime 3D dependency by default.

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
the latter two. Track layout is fixed in this slice. Unknown targets are
rejected rather than silently lost. Each address has at most one independent
full-song clip. Future device IDs need a new version and migration.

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

## Built-in devices and ordered inserts · schema 6

The headless device boundary is `src/devices/`. A prepared `Stream` owns an
immutable `Plan` and a single-consumer `Player`. Stateful effects run on each
of three track buses and the stereo sum. Each chain holds up to 16 ordered
instances; a limiter can run in any slot. A new copy inherits settings but
not processing history. A move keeps the ID and thus compatible history.
A powered-down slot bypasses processing. Mix zero still runs DSP so that
later wet changes can reveal existing tails. Output peaks and reduction
are metered per instance. All registered effects have zero processor
latency. Playback and WAV export never share mutable DSP
state. SF2 bytes are immutable, stored once per loaded asset and shared by
project edits. No parsing or disk I/O belongs in a render call.

`Transport` accepts live revisions and audition cues in bounded mailboxes.
The control side publishes only complete streams, coalesces pending edits,
and reclaims superseded state. A full retirement slot defers adoption,
never audio. The audio side swaps compatible delay/reverb storage, preserves
unchanged filter memory and carries linked gain envelopes into a new revision.
A fixed SPSC queue transfers peaks to the UI; when full, it drops meter
updates, not audio. Seeking clears tails. Held notes compute phase, level
and pan at absolute sample age from independently attached slide targets.

`DeviceRack` is an optional Qt Widgets panel for the mixer, not a second
owner of the song. The standalone `AyaoriRack` lab provides a host, Qt
Multimedia output and a WAV export worker. Its app logic prepares plans
and loads assets on the control thread, not in the audio callback. This is
a prototype bridge to test the devices before desktop integration; large
bank operations may still stall the control thread. Qt and Blender are
not required to compile or run headless tests.

The [device guide](src/devices/README.md) describes the schema 6 manifest,
gesture contract, per-instrument capabilities, limits and reproduction
commands. The v4 fixed rack migrates to the same audible order with host
Mix at 100%, including the master limiter last. Schema 3 belongs to a
separate desktop experiment; 5 is reserved for joint migration. Both are
rejected rather than silently dropping unsupported data.
