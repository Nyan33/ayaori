# Ayaori Studio: test package

This is a development build, **not an installer**. Extract the complete
folder and start AyaoriStudio.exe. Requires x64 Windows and the [Microsoft
Visual C++ x64 Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe).
No install of a DAW, Wine, Blender, instrument or plug-in is required.

Ayaori Studio and demo: GPL-3.0-only. See LICENSE. **SOURCE.txt** next to
the EXE links to the exact project archive, build instructions and external
sources for this commit. The same links are available from the workflow run.
You do not need any source download to run Studio. Third-party components
and optional decorations have separate terms.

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

The test folder uses Qt's Windows platform, Schannel TLS backend and
Windows media integration. The bounded ZIP reader uses the unmodified
[puff decoder by Mark Adler](https://github.com/madler/zlib/tree/v1.3.1/contrib/puff)
(zlib 1.3.1, permissive puff license; see LICENSES/puff.txt, and the
corresponding source in third_party/puff).
The WAVE decoder, MIDI writer and offline mixer are part of Ayaori itself.

The separate `ayaori-vst3-worker.exe` is built with the MIT-licensed
[Steinberg VST 3 SDK](https://github.com/steinbergmedia/vst3sdk/tree/3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96)
and its pinned base, cmake, pluginterfaces and public.sdk submodules.
See `LICENSES/VST3-SDK-MIT.txt`. The source checkout and rebuild commands
are in `docs/LINUX.md` in the project archive; Windows uses the matching
MSVC build in `.github/workflows/studio-smoke.yml`. VST is a trademark of
Steinberg Media Technologies GmbH. Dexed is a test dependency only; no
third-party instrument or compatibility runtime is packaged.

The startup card embeds Manrope and DM Mono under SIL OFL 1.1; their notices
are embedded with the fonts and included in `branding/startup/` in the
corresponding source. The optional startup recording is a separate file with
its own terms in `resources/startup/NOTICE.md`. It is not part of the EXE
or relicensed under the software's GPL license, and no voice library ships.

## Windows audio encoders

The package includes unmodified, separately replaceable x64 DLLs from
[MSYS2 UCRT64](https://repo.msys2.org/mingw/ucrt64/) in `codecs/`.
They remain under their own licenses. For full notices and copyright
attributions see `LICENSES/codecs/` alongside the EXE.

- [LAME](https://lame.sourceforge.io/) MP3 encoding library 4.1 and
  [mpg123](https://www.mpg123.de/) 1.34.1 (LGPL; see `lame-usage.txt`,
  `lame.txt` and `mpg123.txt`). The MP3 encoder is provided by the LAME
  project; SOURCE.txt links to the matching package source and recipe.
- [libFLAC](https://xiph.org/flac/) 1.5.0, libogg 1.3.6,
  [libopusenc](https://opus-codec.org/) 0.3 and Opus 1.6.1 (BSD-style;
  see the respective Xiph notices), plus MinGW-w64 libwinpthread (see
  `libwinpthread.txt`).

The separate dependency-sources artifact contains the matching archives
for LAME, mpg123 and libopusenc, including MSYS2 package recipes and
patches. SOURCE.txt also lists direct HTTPS links and SHA-256 digests.
Extract with `tar --zstd -xf <archive>`, review the PKGBUILD,
then build in the matching MSYS2 UCRT64 environment with
`MINGW_ARCH=ucrt64 makepkg-mingw -s` from that directory. The pinned
package names, SHA-256 digests and file mapping are in
`.github/scripts/windows_codecs.py` in the project archive. The entry points
`libmp3lame-0.dll` and `libopusenc-0.dll` are named `libmp3lame.dll`
and `libopusenc.dll` respectively in this distribution. You may swap
these shared libraries for ABI-compatible modified versions and debug
those changes, including by reverse engineering. Removing them disables
only their respective formats.
