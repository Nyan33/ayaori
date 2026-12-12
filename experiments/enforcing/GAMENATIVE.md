# Bionic runtime compatibility probe

This is a test of two official upstream build artifacts in the Ayaori test
activity, not an installation of the GameNative UI. The negative control is
[48970256690](https://github.com/Nyan33/ayaori/actions/runs/48970256690).
The same Windows binaries, score and desktop reference come from
[48925514985](https://github.com/Nyan33/ayaori/actions/runs/48925514985).

* [Proton Wine 11.0-3 x86_64](https://github.com/GameNative/proton-wine/releases/tag/proton-11.0-3-20261208)
  for Android Bionic. The release identifies commit
  [a6ff158](https://github.com/GameNative/proton-wine/blob/a6ff158bac0451eb0b9963c3294e5c9ad13e616d/LICENSE)
  (Wine LGPL-2.1-or-later). Use the runtime bin, lib and share trees and a
  private prefix seeded from the release's own prefixPack.txz. Mirror the
  [upstream copy step](https://github.com/utkarshdalal/GameNative/blob/b4854de669932a1f3bd769c5604389cf614d6d4a/app/src/main/java/com/winlator/container/ContainerManager.java#L449-L460)
  into system32 and syswow64. C: is private drive_c, W: contains only the test
  files and Z: is the application's own rootfs, never the Android root. The release's documented PROTON_NO_NTSYNC=1
  selects a wineserver-only test without a kernel ntsync requirement.
* [Box64 0.4.2 Bionic](https://github.com/utkarshdalal/GameNative/tree/b4854de669932a1f3bd769c5604389cf614d6d4a/app/src/main/assets/box86_64)
  from the GameNative source tree (blob 7e3794fb0b4e32a2f2dadd2e6a2674b0b2bf0800).
  The [Box64 project](https://github.com/ptitSeb/box64/tree/v0.4.2)
  is MIT; this bundled binary does not by itself establish the precise
  compiler inputs or a redistribution license for the combined payload.

The workflow verifies SHA-256 before extraction and does not upload the
assembled APK or runtime. No runtime binary edits, preload libraries,
special permissions or changes to SELinux. Only Box64 is installed as native
code by Android; no launcher is downloaded into the guest at run time.

Push the isolated experiment/vst3-gamenative branch for the CI test. Require
AOSP ARM64, Enforcing before and after, shell installation, APK target 35,
unprivileged app and child identities, matching input hashes, real VST3
processing, two bit-identical reference renders and a no-note silence render.
A pass establishes only offline replay under the tested policy; **not** strict
W^X for every JIT allocation, production readiness or real-time performance.

## Evidence and privacy

Android keeps its audio files in private storage. The test activity checks
the header, size and peak and reports each full-file SHA-256 via logcat.
The runner compares these to the pinned Windows reference files and checks
the three sets of plug-in traces. No WAV is pulled from the emulator. No
reference WAV or expected output digest is included in the test APK.

Only the fixed test's compact diagnostic trace is relayed via logcat in
numbered chunks. Both the trace file and WAVs stay in app-private storage,
so a missing external storage mount cannot prevent the app from starting.
Missing, reordered or truncated chunks fail verification.
