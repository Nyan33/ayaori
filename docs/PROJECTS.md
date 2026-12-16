# Project folders

**To send a song to another musician:** choose **File → Save as…**, give it a
new name and switch on **Copy audio and SoundFonts**. Resolve missing items,
then zip the *whole new folder*, including the matching `.ayaori.media`
directory when present (for example, `Night.ayaori.media/`). Check the ZIP
contents before sending. A lone `.ayaori` file may not contain the recordings.
The recipient still needs compatible, separately installed plug-ins.

## Save and back up

On your first **Ctrl+S** choose a project name and the **Save in** parent.
For example, saving *Night* in *Music* makes `Music/Night/Night.ayaori`.
**Create project** needs an unused folder name. The next new project suggests
the same parent after a successful save. **Save as…** creates a separate
project identity. Use it to convert an older loose file or keep both versions
when the file on disk has changed.

You can change both switches in **Project → Project settings…** (**Alt+Return**).
Save the project to keep your changes.

- **Copy audio and SoundFonts** collects the original WAV and SF2 files.
  Turning it off leaves existing copies intact; new imports stay linked to
  their original locations. Those links are private to the current profile
  and project location. If you move a linked project, expect to locate its
  files again. Turn copying on and save while you still have the originals.
- **Back up every 30 minutes** writes a new snapshot under
  `Backups/<time>-<suffix>/` only if you have edits since the last save or
  snapshot. A drag delays the backup. A snapshot does not replace your
  saved file or clear the unsaved-changes indicator. Open its `.ayaori`
  and use **Save as…** to resume work in a new folder. Collected media
  travels with the snapshot; links still need their originals. Save a
  received or moved project locally before relying on its backup timer.

## Reuse a source or make a variation

Press **Ctrl+B** to display the browser and open **Project**. Unlike
**Files**, this tab shows what belongs to this song: **Audio**, **Patterns**
and **Automation**. Removing a placement from Arrangement keeps the source.

| To… | In the Project browser |
| --- | --- |
| Play the same phrase on another instrument | Drag the pattern to a free A/B slot on that instrument track, away from existing placements. Editing its notes changes every linked placement. Choose a placement in **Open in Piano Roll** to hear the intended instrument. |
| Make a variation | Right-click → **Duplicate Pattern** (or **Ctrl+D** with the list focused). Place the independent copy on an instrument before opening Piano Roll. A pattern with no placement has no instrument of its own. |
| Bring back a recording or curve | Drag it into Arrangement or use **Place at playhead**. An unplaced automation clip must be placed before editing. |
| Find unused items | Right-click an item → **Select Unused**. This only selects items in the current category. Use **Ctrl** to toggle individual rows or **Shift** to select a range. |
| Remove sources | Use **Delete from Project…** and review the placement count. Cancelling leaves the song unchanged. Recordings still used by a sampler are protected. |

After a successful manual save, Studio can move verified, no-longer-used
copies it owns into **Recovery**. It does not erase the external originals.
Undo in the open session and save to restore a removed source. Backups and
Recovery can contain old or deleted takes; review them before sharing.
There is no automatic expiration of these folders.

## What travels with the song

- **Audio/** and **SoundFonts/** hold collected recordings and banks.
  Identical bytes can share a file without merging their source identities.
- `Presets/` and `<name>.ayaori.media/media/` carry the project-local Kinu and NoRef
  presets and playback data. Keep both even if copying audio is off. This is
  not a copy of the user's preset library or of a NoRef authoring session.
  Ivory Cart's SF2 follows the SoundFont switch above.
- Plug-in state belongs to the project. Executables, installation paths,
  scan results and approval to run plug-ins do not travel with it.
  Install and approve the matching plug-ins on the receiving computer.

## If something is missing

The project opens with **Missing files and plug-ins**. Choose **Continue**
to work on the rest of the song. Reopen the list at **Project → Missing
files and plug-ins…**. Select a row and use **Locate…** for media or
**Relink…** for a plug-in. Reconnect an instrument before its bank.

A red one-bar audio marker is a warning, not a cut: the original placement,
trim, fades and repeats are preserved. Missing plug-ins mark the affected
track. A renamed file can be accepted if its contents match. An unrelated
file with the same name is rejected. Save the repaired project before
moving it again.

See [the wire format](../desktop/FORMAT.md#project-folders-and-the-project-browser-v17)
and [desktop shortcuts](WORKSPACE.md).
