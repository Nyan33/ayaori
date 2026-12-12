# Ayaori Native SDK 2

Build an instrument in C, put a C++ effect after it and hear the result without installing a DAW. **Reed** is an eight-voice synth with note-specific pitch glides. **Trim** has two audio inputs, independent left/right gain and a polarity switch. Both run in the same small offline host.

This is a native **AyPlug** development kit, not VST, a Windows translator or an installer for the main editor. The original [ABI 1 experiments](../README.md) still use their own chip editor and loader. The core DAW does not depend on either build.

## First sound

From the repository root, use a 64-bit C11/C++20 toolchain and CMake 3.20 or newer. No downloads, Qt, audio device, other repositories or SDK registration are required.

~~~sh
cmake -P native/sdk/verify.cmake
~~~

The script builds the host, runs CTest, installs the kit into the build directory, builds the installed examples as a **separate project** and opens both packages. It saves the pair, starts a new process and compares two WAV files byte for byte. Open the **Listen** path printed at the end: two bars and a release tail, 204,000 stereo frames at 48 kHz. A new demo folder is created on each run.

To choose a generator or directory:

~~~sh
cmake -DOUT=build-sdk -DGENERATOR=Ninja -DJOBS=4 -P native/sdk/verify.cmake
~~~

Use a clean output directory when changing platforms or generators. For Visual Studio use a current MSVC x64 developer prompt and the default generator. Local native packages run **inside your process**. Build and inspect sources you trust; a manifest and a hash from an unknown package are not credentials.

## Change the sound

Linux, after the single-config build above:

~~~sh
H="$PWD/build-sdk/installed/bin/ayplug"
P="$PWD/build-sdk/consumer"
S="$P/Reed.ayplug"; F="$P/Trim.ayplug"
A="$(cat "$S.sha256")"; B="$(cat "$F.sha256")"

"$H" list "$P"
"$H" probe "$S" "$A"
"$H" probe "$F" "$B"
"$H" render "$S" "$A" "$F" "$B" dry.wav --set source 1002 0.1 --save dry.aypair
"$H" render "$S" "$A" "$F" "$B" again.wav --load dry.aypair
"$H" render "$S" "$A" "$F" "$B" move.wav --load dry.aypair \
    --at 48000 source 1002 0.95 --at 96000 insert 3002 0.25
~~~

Windows PowerShell, after the multi-config Release build:

~~~powershell
$H = (Resolve-Path build-sdk/installed/bin/ayplug.exe).Path
$P = (Resolve-Path build-sdk/consumer/Release).Path
$S = Join-Path $P Reed.ayplug
$F = Join-Path $P Trim.ayplug
$A = (Get-Content -Raw "$S.sha256").Trim()
$B = (Get-Content -Raw "$F.sha256").Trim()
& $H list $P
& $H probe $S $A
& $H render $S $A $F $B take.wav --set source 1002 0.9 --set insert 3002 0.6 --save sound.aypair
& $H render $S $A $F $B repeat.wav --load sound.aypair
Get-FileHash take.wav,repeat.wav
~~~

Pins above come from **your own local build**. A scan reads only metadata; a probe or render explicitly loads the selected binaries. Choose new output names: the host refuses an existing WAV or preset. The pair stores initial controls, not transport position, voices or later automation; pass timed edits again when repeating a performance. A pair never chooses an executable. A plugin that declines MIDI receives no example notes.

## Write a module

Copy [examples](examples/) somewhere outside this checkout. See the [authoring guide](examples/README.md) and [ABI contract](CONTRACT.md). The installed kit includes plain C headers, a relocatable CMake config and the CLI. The reference host and catalog implementations are in this source directory.

| Job | Entry point |
| --- | --- |
| Metadata-only inventory for an app | [catalog.hpp](catalog.hpp), [catalog.cpp](catalog.cpp), [example manifest](fixtures/Reed.json) |
| ABI and optional author helpers | [ayplug_v2.h](../include/ayplug_v2.h), [aycheck_v2.h](../include/aycheck_v2.h), [aystate_v2.h](../include/aystate_v2.h) |
| Trust check, control and rendering | [host.hpp](host.hpp), [sequence.hpp](sequence.hpp) |
| Asynchronous project banks and preset pair | [media.hpp](media.hpp), [preset.hpp](preset.hpp) |
| Tests, including callback allocation instrumentation | [tests](tests/) |

### Sample-based instruments

For a module implementing the optional media contract, import the **bank file in that module's own format**, not an executable or an arbitrary WAV. Use an existing local project folder. Replace the source and its pin in the shell example with your trusted sampler build.

~~~sh
KEY="$("$H" import "$PROJECT" "$BANK_FILE")"
"$H" render "$S" "$A" "$F" "$B" sample.wav --project "$PROJECT" \
    --bank source "$KEY" --save sampler.aypair
"$H" render "$S" "$A" "$F" "$B" recalled.wav --project "$PROJECT" --load sampler.aypair
~~~

Copy the project's media directory as well as the preset. The hash identifies content, not authority to load code. The instrument decides how to validate the bank and which keys it responds to.

### Platforms

Build **per target**. The CMake helper supports Linux x86-64/arm64, Windows x64, Android arm64. Android development builds can cross-compile without an APK:

~~~sh
cmake -S native/sdk -B build-sdk-arm64 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 \
  -DANDROID_STL=c++_static -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-sdk-arm64 --parallel 2
~~~

This builds target modules and a command-line host only. It does not install an application or grant permission to execute files on a phone. An Android app should ship reviewed matching modules with the build. Do not copy a Windows DLL or run a desktop module scan on Android.

### License

The kit, host, C helpers, examples and documentation are [GPL-3.0-only](../../LICENSE). No separate proprietary SDK exception is granted here. If redistributing these examples or a kit binary, provide the matching source, scripts, text of the license and notices; a package directory is a local build product, not a complete distribution. Preserve third-party rights separately. Your own audio does not automatically acquire the code's license.
