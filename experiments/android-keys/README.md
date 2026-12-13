# Android Live Keys · private instrument lab

This is a separate Android app, not a Studio port. It can play **one known
Windows x64 Dexed 1.1.1 VST3** from the on-screen keyboard. It needs no
network, shared storage, microphones, special permissions, external keyboard
or PC for playback. No piano-roll recording, native plug-in view, VST2 or
arbitrary plug-in loading. There is no bundled score, audio recording, test
tone or input automation in the application.

## Signal path

- MotionEvent pointer IDs own pitches. Multiple fingers can play a chord,
  glide, or share one key. Exit from the keyboard releases the pitch.
  A tap shorter than a pull cannot collapse to a zero-duration note.
  Overflow of the bounded 128-edge queue issues an all-notes release.
- The foreground producer sends at most 32 ordered edges per 256-frame pull
  to a single external Windows worker under Box64 and Wine. The headers in
  `../vst3-host` are identical to desktop Live Keys revision
  `26a02f58dc449c9d50e0d5db171e0f91d4da8de4`. AYK1 hello, request and
  reply are 16, 76 and 2056 bytes respectively. The host rejects the wrong
  class, version, vendor, stream format or invalid note events. It loads
  the default patch, not a restored Studio project.
- Replies are checked for sequence, finite stereo floats and range. Only
  these returned samples go to Android AudioTrack at 48 kHz. The producer
  uses nonblocking writes. There is no app callback that waits on Wine.
  The audio focus listener, watchdog and Stop release the session. Window
  focus loss, cancelled touches, octave changes and Quiet clear held notes.
  After a pause or failure, use Start to begin a fresh process.
- The fixed APK data and script are signed. The Activity and launcher
  independently read their own UID and effective capabilities. The launcher
  checks its Android app domain and its own child process. The installed
  Android-native Box64 executable is read-only under PackageManager.
  No X11 components or old editor executable are carried into this lab.
  Processes with the same app UID are **not a security sandbox**. Do not
  substitute untrusted binaries, disable SELinux or use root.

## Build and test privately

For the engine and first-party shell alone, start with the
[public Android build](../../docs/ANDROID.md). The following procedure
also covers a **private** test fixture. It is not required for Studio.

Use JDK 17 or 21, Android API 35 and Build Tools 35.0.0, CMake 3.25+,
Ninja, a C++20 compiler, and the populated Steinberg SDK at
`3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96` (MIT). This directory is the
working directory. OUT must be an absolute path to a fresh private build
directory. SDK is the absolute SDK path. WIN64 is a MinGW x86_64 toolchain
file defining its C, C++ and resource compilers and Windows target.

```sh
cmake -S . -B "$OUT/linux" -G Ninja -DCMAKE_BUILD_TYPE=Release -DVST3_SDK="$SDK"
cmake --build "$OUT/linux" --target keys
bash test.sh "$OUT/linux/keys" "$DEXED_LINUX"
cmake -S . -B "$OUT/windows" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$WIN64" -DVST3_SDK="$SDK"
cmake --build "$OUT/windows" --target keys
bash build-shell.sh "$OUT/shell.apk"
```

The test script requires the official Linux [Dexed 1.1.1 release](https://github.com/asb2m10/dexed/releases/tag/v1.1.1)
(`Dexed-1.1.1-lnx.zip` SHA-256
`54127bb66a88e5dff23001d2c4141b47da233f71290b02be070e3f7326cb7ba6`).
Use its unpacked `Dexed.vst3` directory. Linux checks cover gesture logic,
queue recovery, local status parsing, malformed replies, VST3 attacks,
release tails, independent notes, held close and restart. The stream test
uses a memory sink and the evidence test uses synthetic logs; neither
establishes phone behavior.

To avoid downloading or redistributing a runtime, `pack.py assemble`
requires one of the exact private, hash-pinned physical lab APKs as BASE.
Both carry the same unmodified [Box64 and Wine inputs](https://github.com/Nyan33/ayaori/blob/07777b0b13babe7ccfc928c92b2ba446f169c8b1/experiments/enforcing/GAMENATIVE.md)
and [Dexed Windows build](https://github.com/Nyan33/ayaori/blob/07777b0b13babe7ccfc928c92b2ba446f169c8b1/experiments/live/dexed.py). It takes only the required
runtime and test assets, preserves the Dexed license and adds the locally
built worker. The previous Activity, package ID, scripts and signature are
never reused. A different ZIP or a newly signed build is **not** accepted
as the fixture. Use an existing private test signing key; do not commit or
share signing material, combined APK, recovered runtime, Wine prefix,
plug-in binaries, proprietary plug-ins or raw device logs.

```sh
python3 -B pack.py assemble "$BASE" "$OUT/windows/keys.exe" "$OUT/assets.zip"
python3 -B pack.py append "$OUT/shell.apk" "$OUT/assets.zip" "$OUT/unsigned.apk"
BT="$ANDROID_HOME/build-tools/35.0.0"
"$BT/zipalign" -P 16 4 "$OUT/unsigned.apk" "$OUT/aligned.apk"
"$BT/apksigner" sign --ks "$KEYSTORE" --out "$OUT/keys.apk" "$OUT/aligned.apk"
"$BT/apksigner" verify --verbose --print-certs "$OUT/keys.apk"
"$BT/zipalign" -c -P 16 4 "$OUT/keys.apk"
"$BT/aapt" dump badging "$OUT/keys.apk"
sha256sum "$OUT/keys.apk" "$OUT/windows/keys.exe"
```

## Physical acceptance

Only use a consenting owner's unlocked ARM64 test device with SELinux
Enforcing. Verify the APK and signing certificate before installing. Do
not uninstall another app or clear its data. Application ID is
`dev.ayaorikeys` and the explicit launcher is
`dev.ayaorikeys/dev.ayaoriqa.LiveKeys`. Audio starts with silence and the
keyboard is armed only after the playback head advances. Use a comfortable
media volume. Do not change volume automatically.

1. Confirm **Live** and the foreground keyboard. Hold C4 for about half
   a second, release for at least 650 ms. Then hold G4 and release the same
   way. Touch coordinates come from the current KEYS_RECT in screen pixels:
   horizontal positions 0.5/8 and 4.5/8, vertical position 0.8. Never send
   input if the app is obscured, unfocused or the screen has changed.
2. Press **Stop**. Check the child's close and exit. Press **Start**, wait
   for a different child PID and a moving track, then play again and stop.
   The installed fixture is reused, not the previous process or held notes.
3. Keep only logs filtered by this app's PID and tag `AyaoriKeys`. Run
   `python3 -B verify_keys.py SESSION.log --worker-sha256 SHA256` on the
   first scoped two-note session. With a cold session followed by Start and
   exactly one C4 press, use `--with-restart` to check both sessions, child
   replacement and the fixture cache state. A different session can be selected with
   `--session N`. The verifier rejects missing edges, PCM windows, wrong
   digests, wrong pitches, return of a still-held note, a stopped playback
   head or incomplete teardown. It expects exactly the two presses above.
4. Verify Enforcing separately before and after. Record actual device, OS,
   route, volume step, output buffer and underruns. A pre-output frequency
   check and moving playback head do not prove a person's perception,
   acoustic output or end-to-end latency. `eventUs` and `replyUs` are
   process-side timestamps, not DAC measurements.

See [the physical acceptance notes](RESULTS.md) for the tested build, actual
route, observed queue occupancy and important limits on latency evidence.
