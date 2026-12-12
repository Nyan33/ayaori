# Offline VST3 control • Windows x64

This isolated experiment never links the Ayaori engine. The Windows build uses
the upstream, unmodified **note-expression-synth** VST3 example, including its
original bundle resources. The host chooses the non-UI **Note Expression
Synth** processor (class 6EE65CD1-B83A4AF4-80AA7929-AEA6B8A0), not the separate
"With UI" class. No editor, sound device, internet connection or Python is
required to render after building. Do not load untrusted plug-ins; a VST3
module is executable code.

## Replay the exact Windows control

Extract everything to a short ASCII path. Keep the bundle directory intact.
From a console in the extracted directory:

    host.exe note-expression-synth.vst3 notes.csv replay.wav
    host.exe note-expression-synth.vst3 notes.csv no-events.wav --silent

Use fresh output names: the host will not overwrite files. Under Wine, prefix
those same commands with the Windows x64 launcher for that environment. Do
not substitute a native ARM or Linux instrument. Preserve the console output
and exit code; bring replay.wav back to the control folder for comparison:

    python verify.py replay.wav

SHA256SUMS covers the original artifact, including the host, plug-in module,
score and control WAV. A guest rendering different PCM must be reported as
such, even if its onset and release envelopes pass. The comparison prints
the largest integer sample difference. The artifact includes the untouched
Windows reference control.wav, repeat.wav, silent.wav and report.json.
The report and hashes are evidence from the Windows run, **not** an Android
compatibility claim.

## Contract

The four monophonic MIDI notes in notes.csv specify absolute start and
release frames at 48 kHz, MIDI key and velocity. Each note-on/off receives
its own in-block offset (256 frames per block; matching note IDs). The
host asks the SDK loader for a VST3 factory, creates IComponent, queries
IAudioProcessor, activates event input and stereo output, sets offline
float32 processing and calls process 657 times including the final short
block. The example's optional setProcessing responds kNotImplemented.
Parameter ID 1 disables random noise at sample 0, including in the silent
counterfactual. There is no host oscillator, resampling, gain or normalization.
The WAV is interleaved stereo PCM16, 168000 frames, 3.5 seconds.

Run verify.py without arguments only in a freshly built bundle before the
output WAVs exist. It requires the absent-bundle test to fail, fresh-process
renders to agree byte-for-byte, a no-events render through the same module
to be silent, both channels to sound per note, and the rests and post-release
tail to return to silence. It tests audio only, not state recall, live latency,
editor windows, other plug-ins or sandboxing.

## Reproduce from source

See .github/workflows/vst3-offline.yml (also in host-source in the artifact)
for exact checkout, packaging and test commands on Windows with MSVC, the
Windows SDK, CMake 3.25+ and Python 3. Install nothing into system VST paths.
From the Ayaori repository root in PowerShell:

    git clone https://github.com/steinbergmedia/vst3sdk.git upstream
    git -C upstream checkout --detach 3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96
    git -C upstream submodule update --init base cmake pluginterfaces public.sdk vstgui4
    cmake -S experiments/vst3-offline -B vst-build -A x64 "-DVST3_SDK=$((Resolve-Path upstream).Path)"
    cmake --build vst-build --config Release --target host note-expression-synth --parallel 4

The target is not part of Ayaori's default CMake configuration. The SDK
v3.8.1_build_84 commit above pins these Git submodules:

- base fcf9da0bd27a16f7f03773a3a39822f28f5c8477
- cmake 054c9143cbb8d47fc4694e473f2ee3b4d951a8f5
- pluginterfaces 4f547e8e102b47de4a8b8aaf343c73b700786372
- public.sdk 586dc5e6c8012c3e4b01c79389375cbe96bdb1da
- vstgui4 5db272256172557818b6158cf0bb2c4410bddb25

Ayaori host, fixture and test scripts: GPL-3.0-only (repository LICENSE).
Steinberg VST3 SDK and sample: MIT. VSTGUI: BSD-3-Clause. See licenses/
in the downloadable bundle for notices, including bundled components.
VST is a trademark of Steinberg Media Technologies GmbH. No endorsement
implied.
