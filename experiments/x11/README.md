# Ayaori app-local Android X11 candidate

This is an isolated build/test component, not a feature build or third-party
binary release. It adds no permission, external mount, app-to-app access,
chroot, loader hook or change to Android policy. The Wine and Box64
binaries are not rebuilt or changed here.

## Build native assets

On an x86_64 Linux runner set `NDK` to **27.2.12479018** (r27c); the default
is `$ANDROID_HOME/ndk/27.2.12479018`. Tools: Bash, Python 3, GNU make, pkg-config,
dpkg-deb, readelf, curl and standard Linux utilities. Run:

```sh
AYAORI_X11_STAGE="$PWD/stage" bash build-native.sh
```

The optional `AYAORI_BUILD_DIRECTORY` overrides the build cache. The six-file
build logic verifies all immutable tarball/.deb hashes. The lock files pin
official Termux repository files by version and SHA-256. Source versions and
recipe references: [Xorg server 21.1.26](https://github.com/termux/termux-packages/blob/d89bb1f944f79c9a56da0e12e3aa1c04ff6301ce/x11-packages/xorg-server/build.sh)
(MIT and other source-file notices) and [libxcb 1.17.0](https://github.com/termux/termux-packages/blob/d89bb1f944f79c9a56da0e12e3aa1c04ff6301ce/packages/libxcb/build.sh)
(MIT). Their path substitution is restricted to this app's data directory.
The Android/Xvfb configuration uses libmd because Android's APK-native
naming and unversioned NDK setup do not need a full OpenSSL build. All other
libs retain the original installed ABI.

The X server runs **only** as its Android app identity. Its private PID
file uses an exclusive create, rejecting stale files and symlinks. The build
requires read-only real/effective/saved UID and GID checks before the
authorization file or any helper is opened. Every ID must equal the same
non-privileged app ID. No system policy or credential changes are needed.
See [Android 13 app policy](https://android.googlesource.com/platform/bionic/+/refs/heads/android13-release/libc/SECCOMP_BLOCKLIST_APP.TXT).
The resulting ELF's imports are checked on each build.

Output:
- `stage/lib/arm64-v8a`: native APK libraries, server, xkbcomp, and probe.
- `stage/guest`: Bionic x86_64 X11 and FreeType/Fontconfig libraries plus exact
  dependency closure. They are data for the already-pinned Box64 instance,
  not native commands to Android. Keep them outside nativeLibraryDir.
- `stage/assets/x11-data.zip`: XKB rules, two X core fonts with verified
  index/alias, DejaVu Sans fonts and app-local Fontconfig config (the latter
  also reads the stock Android fonts).
- `stage/assets/aliases.tsv`: versioned ARM64 SONAMEs that must be symlinked
  from an app-private directory to their read-only Android-installed library
  files. No bytes are copied into executable app-writable storage.

Use these files only for ephemeral CI. Do not upload a complete APK or
redistribute upstream libs. Tests may publish version+SHA, screenshots,
or microphone-free audio output of the isolated fixture.

## Runtime contract

Install through normal package-manager, target SDK 35, app process UID
10000–19999 with effective kernel capabilities zero. Check SELinux Enforcing
on stock test VM before and after. The test package name `dev.ayaoriqa` feeds
into the X11 socket's compile-time path; change both builds together when
changing this name. Extract only data below private `files/rootfs/usr`.

See ../enforcing/run.sh for the private socket, cookie, fonts
and Xvfb launch. No separate APK is required. The Android Activity presents
two snapshots of the app-private, live 640x480 XWD framebuffer before and
after a tap. It does not import images from the Windows test. The tap travels
from Android input through the viewport to the private X11 server via XTEST,
and only a real change in the VST3 callback, parameter getter and visual
checkbox counts as success. The window and audio are exercised separately.

The stock Wine [Explorer desktop](https://github.com/GameNative/proton-wine/blob/a6ff158bac0451eb0b9963c3294e5c9ad13e616d/programs/explorer/desktop.c#L1307-L1416)
and editor run separately under the same signed interpreter and app identity.
The initial probe could map and click an X11 test window but Wine could
not start its own desktop. No launcher hooks or policy changes are used.
The native Fontconfig library is part of the signed APK dependency set;
its source archive is already pinned in packages.lock.

## Optional CPU Vulkan experiment

Use the [lavapipe] commit tag or AYAORI_VULKAN=1 for build-native.sh.
This adds the pinned, unmodified Termux Vulkan loader, Mesa lavapipe,
and native dependencies from graphics.lock to this test APK only. The
additional LLVM library is large. Do not ship this diagnostic package.
Use a fresh build directory and stage when switching graphics profiles.
The optional path does not need GLX, an external display app, a driver
installation or changes to the system Vulkan configuration.

A private per-install manifest names the read-only Mesa ICD in the
package's native library directory. The native probe checks the identity
of the CPU device, swapchain extension, Xlib surface, compatible graphics
queue and surface formats on the same display. Only on success does it
request WineD3D's built-in Vulkan backend for this session. A successful
probe alone is **not** a test of Windows presentation or plug-in rendering.
See [WineD3D renderer selection](https://github.com/GameNative/proton-wine/blob/a6ff158bac0451eb0b9963c3294e5c9ad13e616d/dlls/wined3d/wined3d_main.c#L338-L345)
and [Wine's X11 surface implementation](https://github.com/GameNative/proton-wine/blob/a6ff158bac0451eb0b9963c3294e5c9ad13e616d/dlls/winex11.drv/vulkan.c#L47-L80).

[This ARM64 run](https://github.com/Nyan33/ayaori/actions/runs/49008029728)
started a real 640×480 Wine desktop and reached VST controller creation,
but editor.exe then had no desktop and CreateWindow failed. The new
worker joins Wine **before** Explorer; it waits for the desktop message
loop in its private work directory, then initializes the window. Both
processes run under the same app UID. The test removes no Android restriction.


The [expanded graphics run](https://github.com/Nyan33/ayaori/actions/runs/49013150909)
created a Vulkan Xlib surface on llvmpipe inside the same ordinary APK.
Explorer logged a message loop with HWND 0xC0000005 instead of a working
desktop. The editor did not reach VST load. This does **not** isolate the
cause to Vulkan. The default GDI profile now keeps the small native closure
from the working Explorer control, checks for real desktop messages before
releasing the client and bounds its window-station join. Never reuse
graphics staging directories across the two profiles.
