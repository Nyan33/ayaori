# Optional Ayaori startup jingle (separate media)

`Ayaori-Spark-Soft-Tail.wav` is a finished original Ayaori jingle featuring
a Japanese UTAU Kasane Teto voice performance and original Kinu instrumentation
with a short reverb tail. The recording is supplied for this noncommercial
project separately from the GPL-3.0-only code. This notice does not grant
additional rights to the voice or change any license for the code.

* Voice provider: Mayo Oyamano (小山乃舞世). Voicebank: **TETO-tougou-110401** VCV,
  published by official Kasane Teto circle TwinDrill. Rendered with OpenUtau
  0.1.576 / libworldline. No voicebank, samples, tools, artwork, name branding,
  or other third-party raw materials are packaged by this feature.
* The rendered voice is subject to the [official Kasane Teto voice library
  terms](https://kasaneteto.jp/guideline/voice.html). Check those terms before
  reuse; a use outside their noncommercial permission may require separate
  permission. The WAV here is not covered by the code's GPL license.
* To omit the WAV from builds, configure with
  `-DAYAORI_PACKAGE_STARTUP_JINGLE=OFF` in a fresh build tree or remove the
  optional runtime WAV next to this notice. Nothing in Studio requires it.
  See [Startup](../../desktop/STARTUP.md) for user controls.

For the built-in decoder, the approved 24-bit / 48 kHz stereo WAV's container
uses standard RIFF PCM rather than the extensible PCM tag. The 1,022,400 bytes
of audio samples are unchanged, SHA-256
`a6b24cad29b35a351400081179edb1f1c3583109ac1af27c5a9191d4c0a336c2`.
