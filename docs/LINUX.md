# Linux

Start in the root of the checkout. The editor uses Qt Widgets, not QML.
It needs a C++20 compiler, CMake 3.25+, Ninja, Qt 6.5+ (Widgets, Test,
Concurrent and Multimedia) and the OpenGL development files.

On Debian 13, for example:

```sh
sudo apt install build-essential cmake ninja-build qt6-base-dev \
  qt6-multimedia-dev libgl-dev libopengl-dev libxkbcommon-dev
```

If your distribution ships Qt older than 6.5, install a newer Qt desktop
SDK with Qt Multimedia. Point CMake at its architecture-specific root.
Replace the example path with the one on your machine, or skip this
step for a suitable system Qt.

```sh
export CMAKE_PREFIX_PATH="$HOME/Qt/6.8.2/gcc_64"
```

## Desktop editor

```sh
cmake -S . -B build-studio -G Ninja -DCMAKE_BUILD_TYPE=Release -DAYAORI_DESKTOP=ON
cmake --build build-studio --parallel 3
ctest --test-dir build-studio --output-on-failure --no-tests=error
./build-studio/desktop/AyaoriStudio
```

The tests use Qt’s offscreen platform and a memory sink. They do not prove
a sound card or hardware latency. Launch normally in a desktop session to
listen. If Qt reports a missing platform plugin, check the runtime dependencies
of the selected Qt installation; do not keep `QT_QPA_PLATFORM=offscreen`
set when launching interactively.

## Engine and tests only

No Qt, OpenGL, VST3 SDK or audio device is needed for this configuration.

```sh
cmake -S . -B build-core -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --parallel 3
ctest --test-dir build-core --output-on-failure --no-tests=error
```

## Optional VST3 worker

Use a separate build directory. This fetches only the pinned Steinberg SDK
and required source submodules, not a plugin. No VSTGUI checkout is needed.
Keep the dependency outside the Ayaori tree.

```sh
git clone --branch v3.8.1_build_84 --depth 1 \
  https://github.com/steinbergmedia/vst3sdk.git ../ayaori-vst3sdk
sdk="$(cd ../ayaori-vst3sdk && pwd)"
test "$(git -C "$sdk" rev-parse HEAD)" = 3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96 || exit 1
git -C "$sdk" submodule update --init --depth 1 --jobs 4 base cmake pluginterfaces public.sdk
cmake -S . -B build-vst -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DAYAORI_DESKTOP=ON -DAYAORI_VST3_SDK="$sdk"
cmake --build build-vst --parallel 3
ctest --test-dir build-vst --output-on-failure --no-tests=error
./build-vst/desktop/AyaoriStudio
```

Keep `ayaori-vst3-worker` beside `AyaoriStudio` when moving the build.
Only load trusted plugins. The child process isolates failures; it is **not**
a security sandbox. See the [worker guide](../experiments/vst3-host/README.md)
for additional integration tests using a local Dexed and the SDK’s adelay
example. These plugins are not part of the default test run.
