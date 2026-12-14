# Studio startup

The native Qt splash reports preferences, Studio setup and (only if a
project path was supplied at launch) project loading. Its progress counts
completed steps, not estimated time. It closes immediately when the Studio
window is shown. It does not wait for an animation, an audio device, or
results of asynchronous plug-in discovery. The displayed version comes
from the project build. This desktop feature does not alter the engine or
the Android sandbox.

In **Options → Preferences → Audio**, turn off **Play startup sound** or
choose a local **Startup WAV**; **Default** restores the shipped jingle. The
sound plays once per normal launch on the selected audio output, independent
of a song. Its reverb tail can continue after the splash closes. If the file,
format or device is unavailable Studio continues silently. Local overrides
are standard RIFF PCM WAV files (not the extensible variant), mono or stereo, up to 30 seconds and 16 MiB (also subject
to the existing sample decoder's bounds). Use 48 kHz stereo for the widest
compatibility. The same optional absolute path (`startupWav` in local
preferences) is available for future themes.

`AYAORI_REDUCE_MOTION=1` shows the assembled mark without animation.
`AYAORI_NO_STARTUP_SOUND=1` silences the jingle. Smoke-test commands and
headless Qt offscreen/minimal sessions never autoplay it. There are no
network requests. The [jingle's separate terms and packaging option](../resources/startup/NOTICE.md)
are independent of the Studio code.
