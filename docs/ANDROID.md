# Android

**There is no Android build of the full Studio editor yet.** The desktop
touch layout is not an APK. You can cross-compile the engine and, separately,
build a small test shell. Neither step requires Wine, a VST3 SDK, a plugin,
a signing key, a phone or a network connection once the tools are installed.

## Cross-compile the audio engine

On Linux, use CMake 3.25+, Ninja and the Android NDK. The commands below
were tested with NDK r28c. Point `ANDROID_NDK_HOME` to its unpacked root,
not the parent directory of all installed versions. Start in the Ayaori
checkout and use a separate build directory from the desktop build.

```sh
cmake -S . -B build-android -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 \
  -DANDROID_STL=c++_static -DAYAORI_CORE_ONLY=ON
cmake --build build-android --target ayaori_core --parallel 3
```

Output: `build-android/libayaori_core.a`. Link the CMake target `ayaori_core`
to include its Neptunia dependency automatically. For manual linking, pass
`build-android/third_party/neptunia/libneptunia_dsp.a` after the core archive.
These are static ARM64 libraries, not an app. They have no Android audio
output or UI by themselves. To check the
architecture on a Linux x86-64 build machine:

```sh
"$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf" \
  -h build-android/libayaori_core.a | grep Machine | sort | uniq -c
```

Every object should report `AArch64`. The desktop tests run on the host;
cross-compilation alone does not establish playback on a device.

## Build the Live Keys diagnostic shell

This is a **separate** single-instrument experiment, not a frontend for
the archive above. Install JDK 17 or 21, Bash, `zip`, the Android SDK
platform for API 35 and Build Tools 35.0.0. Set `ANDROID_HOME` to the SDK
root. From the repository root, give the script a new output file:

```sh
mkdir -p build-keys
bash experiments/android-keys/build-shell.sh "$PWD/build-keys/shell.apk"
```

The script compiles Java, builds the unsigned shell and checks its app ID,
launcher and lack of requested permissions. It refuses to overwrite the
output. **Do not install this file as a working instrument:** it contains
neither native runtime nor plugin.

The [lab notes](../experiments/android-keys/README.md) include Linux tests
with a local Dexed and the separate private-device procedure. The latter
requires a specific private fixture, intentionally absent here. There are
no bundled Windows plugins, compatibility runtimes or signing materials.
The [physical test](../experiments/android-keys/RESULTS.md) exercised one
instrument on one Android 14 ARM64 device. The playback head advanced with
no reported underruns, but the queue alone held about 97–99 ms of audio.
That is not a measurement of touch-to-speaker latency, nor evidence that
other plugins or devices work.
