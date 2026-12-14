# Ayaori Studio: test package

This is a development build, **not an installer**. Extract the complete
folder and start AyaoriStudio.exe. Requires x64 Windows and the [Microsoft
Visual C++ x64 Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe).
No install of a DAW, Wine, Blender, instrument or plug-in is required.

Ayaori Studio and demo: GPL-3.0-only. See LICENSE and Ayaori-source.zip
(the matching source and build scripts). Third-party components and optional
decorations have separate terms.

The desktop host includes GPL-3.0-only headers and reference code from
the Ayaori plug-in SDK; see `third_party/ayplug/SOURCE.md` in the source
archive. Downloaded AYPLUG instruments and their optional companion editors
and models are not distributed as part of this package.

The bundled Neptunia DSP and Qt panel are AGPL-3.0-only. See
third_party/neptunia/LICENSE, NOTICE and SOURCE.md in the source archive.
The four separately replaceable PNG files are distributed under CC BY-SA
4.0 with their own resources/neptunia/LICENSE-assets and NOTICE. They are
not part of either executable and can be omitted for vector controls.

The application dynamically links the unmodified open-source Qt 6.8.3
libraries by The Qt Company Ltd and other contributors. Qt is available
under the GNU Lesser General Public License version 3 and other licenses;
see LICENSES/LGPL-3.0-only.txt and LICENSE. The Qt DLLs may be replaced
with ABI-compatible builds; this package imposes no restrictions on
debugging or reverse engineering those changes. No Qt SDK is embedded.

Corresponding Qt sources, third-party notices and build instructions:

- [Qt 6.8.3 source archives](https://download.qt.io/archive/qt/6.8/6.8.3/submodules/)
- [Qt Base](https://code.qt.io/cgit/qt/qtbase.git/tree/?h=v6.8.3)
- [Qt Multimedia](https://code.qt.io/cgit/qt/qtmultimedia.git/tree/?h=v6.8.3)
- [Third-party code and attributions](https://doc.qt.io/qt-6.8/licenses-used-in-qt.html)
- [Building Qt from source on Windows](https://doc.qt.io/qt-6.8/windows-building.html)

The test folder uses Qt's Windows platform and Windows media integration.
The WAVE decoder, MIDI writer and offline mixer are part of Ayaori itself.

The separate `ayaori-vst3-worker.exe` is built with the MIT-licensed
[Steinberg VST 3 SDK](https://github.com/steinbergmedia/vst3sdk/tree/3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96)
and its pinned base, cmake, pluginterfaces and public.sdk submodules.
See `LICENSES/VST3-SDK-MIT.txt`. The source checkout and rebuild commands
are in `docs/LINUX.md` inside Ayaori-source.zip; Windows uses the matching
MSVC build in `.github/workflows/studio-smoke.yml`. VST is a trademark of
Steinberg Media Technologies GmbH. Dexed is a test dependency only; no
third-party instrument or compatibility runtime is packaged.

The startup card embeds Manrope and DM Mono under SIL OFL 1.1; their notices
are embedded with the fonts and included in `branding/startup/` in the
corresponding source. The optional startup recording is a separate file with
its own terms in `resources/startup/NOTICE.md`. It is not part of the EXE
or relicensed under the software's GPL license, and no voice library ships.
