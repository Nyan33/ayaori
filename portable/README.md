# Portable plug-in data

No migration, registry entry, download or background writer is required.
An editor creates data only on **Save new**. Project Save/Save As, project
media, system preferences, explicitly named CLI exports and third-party
plug-ins' own private behavior are not redirected.

| Source | Derived folder | Writer |
| --- | --- | --- |
| Built-in Kinu | `<Studio dir>/Ayaori.data/Plugins/org.ayaori.kinu/Presets/` | Edit Kinu → save icon (`.kinu`) |
| [External AyPlug 2 instrument](../desktop/AYPLUG.md) | `<package>.data/<id>/Presets/` | Studio → Project → AYPLUG → Save new preset (`.aypreset`) |
| External AY1 | `<package>.data/<id>/Presets/` | ay-studio → File → Save preset (`.aypreset`) |

For example, `D:\Music\Nessie.ayplug` keeps presets in
`D:\Music\Nessie.ayplug.data\org.ayaori.nessie\Presets`. A copy on a different
drive has its own sibling. Move the package **and** its data folder together.
Use a different parent for each copy if you override its location. Renaming a
package changes its sibling name. No file is moved, copied or erased for you.
Open old presets manually; this never changes the default save folder.
An explicitly chosen data parent becomes active after a successful save and
only for the lifetime of that editor. Hover over the destination for the
full path. On a read-only installation, choose a writable local folder. On
Windows, do not choose C: or an alias of its volume.

### Host boundary

`plugin_data.hpp` is a C++20 host helper, not a module callback. Construct
`Location::external` from trusted, verified package metadata, or
`Location::builtin` from the application directory and a stable ID.
The module receives **no** storage path. `directory()` is a pure calculation;
`present()` checks the existing tree without creating it. `saveNew()` stages
a non-empty blob in the destination directory and publishes without replacing
an existing name. No preset format changes are needed. `Kind::Files` is an
opt-in sibling for a host explicitly saving auxiliary data, not a new
automatic export. No project media or WAV is copied there. Studio does not
gain an ABI 2 module loader through this helper.

Use a trusted local filesystem. The helper rejects unsafe names, linked
directories, path traversal, UNC/device paths, C: and linked aliases;
it is not a sandbox against privileged filesystem changes, arbitrary
third-party code or remote filesystems disguised as local mounts. An
unavailable directory or failed atomic publication is an error, never a
reason to fall back to another volume. A failed operation may leave
an empty directory. Keep component-specific size and decode bounds.
Run all storage work off the audio callback.

### Regression checks

Use a writable local, non-C: build location. After the usual desktop build:

~~~sh
ctest --test-dir build -R 'portable_|desktop_kinu|catalog_' --output-on-failure
~~~

`portable_data` covers independent copies, relocation, Files vs Presets,
concurrent no-overwrite publication, invalid Windows names and aliases.
The POSIX cases include real permission changes, links and a three-byte
file limit to force a partial write. `portable_dialog` exercises cancel,
collision and recovery from C: via a real Qt folder picker. `--smoke-kinu`
saves and reloads a sound with its samples after the source WAVs are gone.
For [native AY1 builds](../native/README.md), the `NESSIE_studio` and
`GINNY_studio` tests save beside isolated trusted copies, reload and
compare MIDI audio with the command-line render.
