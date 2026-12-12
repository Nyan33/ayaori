# Ayaori Studio: test package

This is a development build, **not an installer**. Extract the complete
folder and start AyaoriStudio.exe. Requires x64 Windows and the [Microsoft
Visual C++ x64 Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe).
No install of a DAW, Wine, Blender, instrument or plug-in is required.

Ayaori, original bundled artwork and demo: GPL-3.0-only. See LICENSE and
Ayaori-source.zip (same source as this build, including the asset scripts).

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
