# Studio startup

The native Qt splash reports preferences, Studio setup and (only if a
project path was supplied at launch) project loading. Its progress counts
completed steps, not estimated time. Ordinary launches do not wait for an
animation, an audio device, plug-in discovery or update checks. The version
comes from the project build. This desktop feature does not alter the engine
or the Android sandbox.

## Studio setup

On a new profile, once the workspace and any requested document are ready,
the bar fades out, the mark travels to the upper left and the setup surface
expands across the available desktop. **Welcome to Ayaori Studio** leads
straight to update preferences, appearance and optional plug-ins. Setup
uses text, including in the later update dialog and plug-in help windows.
No update check or download happens just by opening setup.

- **Updates** is off by default. Opting in allows a check for Studio and
  managed plug-in releases on GitHub on subsequent launches. Choose
  **Options → Check for updates** for a one-time check. An offer is not
  an installation: review the items and use **Update selected** or **Later**.
  Studio updates are staged separately. Save your work and close Studio
  before using the new copy.
- **Appearance** previews six finishes in the actual Studio palette.
  Change them at any time with **Options → Theme**.
- **Plug-ins** is optional. **?** opens a description without installing
  anything. **Install** asks for a destination the first time and
  reuses that folder thereafter. Only a successful installation registers
  the folder for discovery. This does not authorize an executable. A failed
  transfer can be retried or skipped. **Cancel installation** keeps the
  dialog open until the transaction has ended.
- **×**, **Alt+F4** or **Esc** during first-run setup exits Studio without
  opening the workspace. An unfinished setup resumes on the next launch.
  During installation, use **Cancel installation** and wait for it to stop.
- **Skip setup** opens the current Studio workspace and preserves your
  place. Resume via **Options → Studio setup**. Completing setup applies
  the previewed theme. The final **Open Studio** button is available
  immediately, or wait briefly for the transition.

The local `studio-setup.json` sidecar, next to `preferences.json`, stores
progress, options and the chosen folder, never a project, access token or
plug-in trust decision. An existing profile with preferences skips the
automatic wizard. Unknown sidecar versions are not overwritten and never
enable a network check. A partially completed setup resumes at the same
step (the former first step becomes Welcome), but downloads never restart
on their own.

## Startup sound

Even on the first launch, the independent startup sound respects your audio
preferences. Turn off **Play startup sound** in
**Options → Audio settings** or choose a local **Startup WAV**; **Default**
restores the shipped jingle. The sound plays once on the selected audio
output, independently of a song. Its reverb tail can continue after the
splash closes. No wizard or update step waits for it.
The [jingle's separate terms and packaging option](../resources/startup/NOTICE.md)
are independent of the Studio code.

Local overrides are standard RIFF PCM WAV files, mono or stereo, up to 30
seconds and 16 MiB (also subject to the existing sample decoder's bounds).
Use 48 kHz stereo for the widest compatibility.

- `AYAORI_REDUCE_MOTION=1` shows the assembled mark without animation.
- `AYAORI_NO_STARTUP_SOUND=1` silences presentation audio. Smoke-test commands
  and headless Qt offscreen/minimal sessions never autoplay it.
- `AyaoriStudio --smoke-first-run DIR` drives the real Studio window,
  menus and dialogs in a temporary profile. It simulates directory
  selection and transfers so CI makes no Internet requests
  and installs no plug-ins. It is not a live update test.
