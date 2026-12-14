# Native desktop VST3 worker

The optional Steinberg SDK worker owns the plug-in lifecycle. Only choose
installed VST3 bundles you trust: an external process is **not a sandbox**.
Project open and folder scans do not authorize a new module to run.
Arrangement playback and export use immutable cached stems, not live
synthesis. A separate opt-in instance can play the selected instrument
without running or rewriting the arrangement.

## Play the selected instrument

1. Use **Options → Plug-in folders** to check the search folders and
   **Apply and rescan**. Press **Ctrl+Shift+T**, switch on **VST3**, choose
   an instrument and confirm its path. To restore a saved patch, select
   the track and use **Project → VST3 → Attach / relink instrument** instead.
   See the [Studio browser guide](../../desktop/LIBRARY.md#load-a-vst3).
2. Open the piano roll and use **Project → VST3 → Play on typing keyboard**
   (**Ctrl+K**) or the keyboard icon. Click the piano roll if focus is in
   another control.
3. **A W S E D F T G Y H U J K** play chromatic C4–C5. The same positions
   work on the Russian layout. **Z/X** move by an octave. Hold multiple keys,
   or press and slide on the piano strip. With note audition enabled,
   editing a note also sends a short preview. The two inputs can share a
   pitch without prematurely releasing it.
4. **Esc** or **Ctrl+K** turns monitoring off. **Stop** also rewinds.
   Changing tracks, hiding the roll, switching projects or changing audio
   devices disarms. Focus loss releases held notes. A changed patch of the
   same trusted instrument restarts the monitor with the new state.
   A failure stops monitoring; press **Ctrl+K** to retry.

This is a dry monitor for **one** selected, zero-reported-latency instrument:
static gain, balance, mute and master gain apply; track automation, effects,
proprietary editor windows, USB MIDI and live recording do not. The monitor
never enters a saved clip or export. Playback and export keep their original
cached VST3/insert path. Other tracks keep playing if the live child fails.

The IPC worker uses 48 kHz stereo float32, 256 frames per pull. It can
queue up to ceil(requested device frames / 256) + 2 blocks (3–18), not
counting the backend. This is **not** a measured keyboard-to-speaker delay.
After release it renders until 12 quiet blocks or a three-second tail cap.
The device route, physical latency and practical buffer settings need a
real hardware test. The host uses a bounded timeout and on failure allows a
fresh start; it does not automatically launch a failing module again.

## Build and limitations

- SDK pin: VST 3.8.1, commit `3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96`.
- Configure with `-DAYAORI_VST3_SDK=/absolute/path/to/sdk` and optionally
  `-DAYAORI_DESKTOP=ON`. No SDK, DLL, plugin, or auto-download is bundled.
- Studio: use the VST3 filter in Add Instrument / Add FX or the VST3 mixer
  menu. Compatible multi-class bundles can expose separate processors via
  moduleinfo.json. A linked track replaces the
  previous built-in instrument until detached. Playback and WAV use the same
  cached result. A project stores its processor state and class/binary
  identities, not the plugin's install path. Relink a trusted local copy on a
  new Studio session. An explicit relink of another build must match the
  stored class and accept the processor state before its fingerprint is
  updated. This prototype accepts float32 stereo instruments with
  one output, arrangements up to 30 seconds, and plain MIDI notes only.
  The generic parameter dialog lists parameters from the actual controller;
  native editor embedding is out of scope here.
- Export resamples the 48 kHz cache to the selected rate. Audio export refuses
  a missing/stale cache instead of silently substituting another instrument.
- One zero-latency stereo VST3 insert per track can precede the built-in
  insert chain. It has saved Mix and Bypass; bypass is dry, and the same
  cached result feeds playback and export. VST3 effect parameter editing,
  ordering/interleaving with native inserts, master inserts, reported
  latency compensation, native editors, true low-latency playback,
  and the Wine/Box64 Android backend are not wired in. The phone lab is separate.

Worker commands use one-based track numbers 1–16, never a master index.
Only an explicit instrument `bind` can activate an unused slot. Binding an
effect, live monitoring or relinking a missing instrument cannot. Legacy
projects keep their original three tracks when a new track is added.

Run the fixture with the published, unmodified Dexed 1.1.1 Linux VST3
from https://github.com/asb2m10/dexed/releases/tag/v1.1.1:
```sh
python3 experiments/vst3-host/smoke.py \
    build/experiments/vst3-host/ayaori-vst3-worker v1.ayaori /path/Dexed.vst3
QT_QPA_PLATFORM=offscreen build/desktop/AyaoriStudio \
    --smoke-vst /tmp/ayaori-smoke /path/Dexed.vst3 /path/adelay.vst3
```

Also run the interactive protocol checks with a local, unmodified Dexed
1.1.1 instrument. The project parameter controls must match that fixture.

```sh
python3 -B experiments/vst3-host/live_smoke.py \
    build/experiments/vst3-host/ayaori-vst3-worker v1.ayaori /path/Dexed.vst3
cmake -S . -B build -DAYAORI_DESKTOP=ON \
    -DAYAORI_VST3_SDK=/path/to/vst3sdk \
    -DAYAORI_TEST_VST3_INSTRUMENT=/path/Dexed.vst3 \
    -DAYAORI_TEST_VST3_EFFECT=/path/adelay.vst3
cmake --build build --config Release
ctest --test-dir build -C Release -R 'desktop_(live_|vst3|audio)' --output-on-failure
```

The offline Python fixture checks the same MIDI and Dexed on tracks 3
and 16. Add `--effect /path/adelay.vst3` to that command to verify the
insert on track 16 too. The live fixture also opens the last track.

The optional effect is Steinberg's adelay sample. Omit that argument to
test just the instrument. The Qt headless checks exercise the keyboard
button, shortcuts, touch gestures, note release, parameter changes and
the existing cached path. The `trial-*` directory under
`desktop/proof-vst3` contains screenshots of the desktop and touch layouts.
The tests read memory, not a physical audio device. The fault and queue
fixtures also run without the VST3 SDK or any external plug-in.

The worker additionally exposes two opt-in diagnostic commands:
```sh
ayaori-vst3-worker param linked.ayaori 3 /path/Dexed.vst3 1823063846 1 --confirmed mono.ayaori
ayaori-vst3-worker fx dry.wav /path/adelay.vst3 0cdbb66985d548a9bfd8371909d24bb3 0.5 wetdry.wav
```
The latter exercises a 48 kHz stereo effect in isolation; a mix of zero
preserves the PCM exactly. The
Mono test requires state restoration after activation, before the first
process block: restoring earlier preserved the saved switch but not the
synth's audio behavior.
