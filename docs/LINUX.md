# Build Ayaori Studio on Linux

Linux Studio is built locally from source. There is no Linux Studio ZIP or
Linux Studio build in GitHub Actions; the official build targets Windows x64.
This does not affect the separate plug-ins that offer Linux downloads.

The desktop editor uses Qt Widgets, not QML. Use a C++20 compiler, CMake
3.25 or newer, Ninja, OpenGL development libraries, and one Qt **6.5 or
newer** installation with Widgets, Concurrent, Multimedia, Network and
Test. You do not need the Steinberg SDK unless you want
[external VST3 plug-ins](#optional-vst3-worker).

## Get the source

Use a checkout or extract a GitHub **Source code** archive of the revision
you want to build. If you have Git:

```sh
git clone https://github.com/Nyan33/ayaori.git
cd ayaori
```

Run the following build commands from the source directory. The package
manager commands install development dependencies, not Studio.

## Ubuntu and Debian

On Ubuntu 26.04, install the compiler and use Ubuntu's Qt packages from
Universe. Debian 13 uses the same package names.

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build git pkg-config \
  libgl-dev libglx-dev libegl-dev libopengl-dev libxkbcommon-dev libxcb-cursor0
sudo apt install qt6-base-dev qt6-multimedia-dev
```

Ubuntu 24.04's [system Qt 6.4.2](https://packages.ubuntu.com/noble/qt6-base-dev)
is below Studio's minimum. Run **only the first two commands** above for the
tools and system libraries. Then use the official
[Qt Online Installer](https://doc.qt.io/qt-6.8/qt-online-installation.html)
to install a desktop Qt kit (Linux GCC 64-bit on x86-64) and its **Qt
Multimedia** add-on for the same Qt version under your home directory.
Use a Qt 6.5 or newer kit; in the shell where you will build, select
the actual kit path. Replace the version in this example with yours:

```sh
export CMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/gcc_64"
```

Use a fresh build directory if you switch between system Qt and a separate
kit; CMake caches the earlier paths. Do not mix the modules of two Qt kits.
Ubuntu 26.04 provides a newer
[Qt Multimedia development package](https://packages.ubuntu.com/resolute/qt6-multimedia-dev)
that matches its system Qt.

## Fedora

```sh
sudo dnf install gcc-c++ cmake ninja-build git pkgconf-pkg-config \
  qt6-qtbase-devel qt6-qtmultimedia-devel libglvnd-devel libxkbcommon-devel
```

Use [Fedora's Qt base](https://packages.fedoraproject.org/pkgs/qt6-qtbase/qt6-qtbase-devel/)
and [Qt Multimedia](https://packages.fedoraproject.org/pkgs/qt6-qtmultimedia/qt6-qtmultimedia-devel/)
packages together. No custom Qt prefix is needed for system packages.

## Arch Linux

Use the current system package set. This command includes a full system
upgrade so the Qt packages do not get upgraded separately from their dependencies.

```sh
sudo pacman -Syu --needed gcc cmake ninja git pkgconf qt6-base qt6-multimedia \
  libglvnd libxkbcommon
```

See [Arch's Qt base](https://archlinux.org/packages/extra/x86_64/qt6-base/)
and [Qt Multimedia packages](https://archlinux.org/packages/extra/x86_64/qt6-multimedia/).
No custom Qt prefix is needed.

## NixOS

Use a development shell with a recent Nixpkgs package set. This example uses
the [Qt environment from the NixOS wiki](https://wiki.nixos.org/wiki/Qt),
which already includes Qt Base. It adds Multimedia and the Wayland backend,
without installing Studio system-wide or changing the NixOS configuration.

```sh
nix-shell -E '
let
  pkgs = import <nixpkgs> {};
  qt = pkgs.qt6.env "ayaori-qt6" [
    pkgs.qt6.qtmultimedia
    pkgs.qt6.qtwayland
  ];
in pkgs.mkShell {
  nativeBuildInputs = with pkgs; [ cmake ninja pkg-config git ];
  buildInputs = [ qt pkgs.libglvnd pkgs.libxkbcommon ];
}'
```

If your system does not define `<nixpkgs>`, add
`-I nixpkgs=/path/to/your/pinned/nixpkgs` to that command. Configure, build,
test and launch in the same shell so the Qt libraries and platform/audio
plugins agree. This is a local development shell, not a flake or Nix package
for installing Studio.

## Desktop editor

```sh
cmake -S . -B build-studio -G Ninja -DCMAKE_BUILD_TYPE=Release -DAYAORI_DESKTOP=ON
cmake --build build-studio --parallel 3
mkdir -p build-studio/test-tmp
TMPDIR="$PWD/build-studio/test-tmp" ctest --test-dir build-studio --output-on-failure --no-tests=error
./build-studio/desktop/AyaoriStudio
```

The long WAV export tests need several hundred MiB of temporary space.
The commands put test files in a writable directory beside the build rather
than assuming that the system's `/tmp` has enough room.

The x86-64 desktop build and automated tests have been checked on Debian 13
with Qt 6.8.2. The other distro sections describe dependency setup; they are
not separate CI builds. Tests use Qt's offscreen platform and a memory sink,
so a successful test run does not verify your audio device or hardware latency.
Launch in a desktop session to listen. If Qt reports a missing platform
plugin, check the runtime dependencies of your chosen Qt kit rather than
mixing system Qt plugins with a separate kit. Do not set
`QT_QPA_PLATFORM=offscreen` for interactive use.

### Per-user launcher (optional)

Studio has no CMake install target. Keep the build directory (including
`ayaori-vst3-worker` if you enabled it) and the Qt kit you built with. To run
the editor from outside the checkout, add a symlink without installing
anything as root:

```sh
mkdir -p "$HOME/.local/bin"
ln -s "$PWD/build-studio/desktop/AyaoriStudio" "$HOME/.local/bin/ayaori-studio"
"$HOME/.local/bin/ayaori-studio"
```

Use your actual build path if you chose a different directory. To remove the
launcher, delete only the symlink. With NixOS, launch from the same
development shell; a symlink alone does not recreate that environment.

## Engine and tests only

No Qt, OpenGL, VST3 SDK or audio device is needed for this configuration.

```sh
cmake -S . -B build-core -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --parallel 3
mkdir -p build-core/test-tmp
TMPDIR="$PWD/build-core/test-tmp" ctest --test-dir build-core --output-on-failure --no-tests=error
```

## Optional VST3 worker

Use this only for native Linux VST3 plug-ins. The default editor and native
Ayaori `.ayplug` bundles do not need the Steinberg SDK.

Use a separate build directory. This fetches only the pinned Steinberg SDK
and required source submodules, not a plug-in. No VSTGUI checkout is needed.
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
mkdir -p build-vst/test-tmp
TMPDIR="$PWD/build-vst/test-tmp" ctest --test-dir build-vst --output-on-failure --no-tests=error
./build-vst/desktop/AyaoriStudio
```

Keep `ayaori-vst3-worker` beside `AyaoriStudio` when moving the build.
Only load trusted plugins. The child process isolates failures; it is **not**
a security sandbox. See the [worker guide](../experiments/vst3-host/README.md)
for additional integration tests using a local Dexed and the SDK’s adelay
example. These plugins are not part of the default test run.
