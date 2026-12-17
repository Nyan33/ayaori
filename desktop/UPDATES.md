# Studio setup and updates

**Nothing is required to start a blank session.** Use **Options → Studio
setup…** to revisit the choices. The first-install list ships with Studio
and does not contact a server. Select only the instruments and effects you
want, then use **Install**. The first installation asks for an
existing writable local folder; subsequent selections reuse it. Choose a
data drive with room for both the package and its temporary replacement.
The installer does not silently fall back to your system profile.

- **Check at startup** is optional. When off, startup makes no update
  request. **Options → Check for updates…** asks for a check once.
- Checking reads published stable release metadata for Studio and the
  supported plug-ins already present in the chosen folder. This reveals
  which official repositories are being checked to GitHub. It sends no
  project, username, local path, access token or plug-in data.
- A check is not permission to download anything. The update dialog
  shows current and offered versions; deselect anything to leave alone
  or choose **Later**. No selection means no changes. The **?** button
  opens written details, including a manual path for unavailable builds.
- After installation Studio scans the chosen folder for metadata. No
  processor or editor is started here. Review and approve the installed
  code separately as described in [AYPLUG.md](AYPLUG.md). Native code
  runs in-process, not in a sandbox.
- Studio updates are **side by side**. After a successful download,
  open the staged folder, save your work and exit the old Studio before
  starting the new copy. No executable, installer or shell command is
  launched automatically. Existing data and the old app remain in place.
  If the release is not a supported portable build or its destination is
  unwritable, use the [official releases](https://github.com/Nyan33/ayaori/releases).
  CI test artifacts and prereleases are not automatic updates.

## Supported first-install packages

The checked-in catalog contains the GitHub-published ZIP size, SHA-256
and extracted file inventory fingerprint for each target below.

| Package | Stable version | Windows x64 | Linux x64 |
|---|---|---|---|
| Ginny | 1.1.0 | Yes | Yes |
| Nessie | 1.1.0 | Yes | Yes |
| NoRef | 1.1.0 | Yes | Yes |
| Kinu | 1.0.0 | Yes | Yes |
| Noire Roku (NoireSix.ayplug) | 1.0.0 | Yes | Yes |
| Neptunia | 1.0.0 | Yes | Yes |
| Ivory Cart | 1.0.0 | Yes | Yes |
| Adagio | 1.0.1 | Yes | Yes |
| Blanc Forge | 1.0.1 | Yes | Yes |
| Vesper Veil | 1.0.0 | Yes | Yes |

Adagio 1.0.1 and Blanc Forge 1.0.1 have native Windows and Linux x86-64 packages. No ARM or Android install is offered for either.

Kinu's official 1.0.0 Windows and Linux x64 releases use the built-in
Studio editor. No CI artifact or source download is installed.
The Studio effect profile currently supports Neptunia 1.0.0 only.
Companion editors still require a compatible Qt runtime/compiler and
the user's separate approval. No other platform,
external VST plug-in, arbitrary URL or repository is implicitly added.

Offline catalog refresh fixtures use version-qualified metadata for historical
releases (e.g. `ayaori-adagio-v1.0.0.json`); the current release keeps
`ayaori-adagio.json`.

## Integrity, cancellation and recovery

Catalog entries are compiled into the application. For an update, Studio
reads the exact allowlisted repository's GitHub Releases API over validated
HTTPS. The API's SHA-256 digest, byte length, version and target are frozen
for that confirmation. No digest means no automatic installation. Known
pinned versions cannot silently change. Requests follow only GitHub's exact
HTTPS release asset hosts. This trusts the Studio distribution, GitHub and
the official repository maintainers; a digest is **not** an independent
publisher signature. Studio does not mark modules trusted after a match.

The worker checks the whole ZIP before extraction, including skipped
source and demo content in the digest. The restricted profile accepts
single-disk ZIP32, stored or DEFLATE, with portable paths and no encryption,
comments, extra fields or data descriptors. Paths, case aliases, special
files, links, overlaps, declared sizes, expansion and extracted CRCs are
checked. The maximums are 4,096 entries; 64/128 MiB downloaded/expanded
for plug-ins and 192/512 MiB for Studio. Only the intact requested bundle
is installed. Processor, optional editor, model, architecture, ABI, ID and
version are checked without loading code. All network and file work runs
outside the audio callbacks.

The installer stages the complete selection inside private temporary
directories on the destination volumes before publishing any package.
It never imports projects, running modules, presets or files in a sibling
`.ayplug.data` folder. A package can be replaced only if its full file
inventory matches its local installation receipt or an exact known
manually unpacked release. Files modified inside a package require a
manual update. Receipts detect changes; they are not execution approvals.

Use **Cancel installation** to roll back the selection, then retry. An
existing or locked destination is not overwritten. Linux uses atomic
directory exchange when supported. On Windows, the old directory is
temporarily moved aside before switching in the new one. Per-directory
renames are atomic, not an entire multi-volume transaction. If a lock
prevents recovery, the error shows the preserved recovery path. After a
hard power loss, close all Studio instances, check for a hidden
`.ayaori-*.ayplug.data/previous` and restore the old directory if the
plug-in is missing. Remove an abandoned `.ayaori-install.lock` only after
confirming no installation is active and any user data is safe.

## Release maintainers

A supported stable Studio package is named
`AyaoriStudio-X.Y.Z-windows-x86_64.zip` (or `linux-x86_64`). Its tag must
be `vX.Y.Z`. Use the strict ZIP profile above. Place the portable files
at the root or directly under `AyaoriStudio/`. The accompanying
`release.json` contains `format: "ayaori-studio"`, `version`, `target`
and `sha256` for the main executable. The Windows build generates it
from the configured CMake version and executable. This manifest does
not substitute for the independently retrieved GitHub asset digest.
After every green push to main, the Windows workflow publishes the version
in the top-level `CMakeLists.txt` if it is newer than the existing stable
tags. Bump that version for a new release. A rerun leaves published
downloads and their tags intact. Project source and matching dependency
sources are linked separately from the application ZIP.

Regenerate first-install pins from explicit official tags after
reviewing and updating the list in the script. Neither configuring nor
building Studio performs this network operation.

```sh
python3 tools/refresh_update_catalog.py > candidate.inc
diff -u desktop/update_pins.inc candidate.inc
ctest --test-dir build -R desktop_update_transactions --output-on-failure
```

For offline verification use `--from-directory DIR` with the original
GitHub release payloads named `ayaori-<id>.json` and their unmodified
ZIPs. Run `build/desktop/studio_update_test --verify-directory DIR`
to recheck installation, metadata-only native discovery and manual
package comparisons. Plain CTest links an in-memory test transport only.
No remote release or test credential is needed.

The bounded raw DEFLATE decoder is unmodified Mark Adler
[puff in zlib v1.3.1](https://github.com/madler/zlib/tree/v1.3.1/contrib/puff).
See the license notice in `third_party/puff/puff.h`.
