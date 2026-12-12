# Working on Ayaori

Read [Architecture](ARCHITECTURE.md) for boundaries and [Roadmap](ROADMAP.md) for acceptance tests. This is a design baseline. There is no build or test command yet. Document the first reproducible commands when the targets exist.

- Keep Linux and Android first-class. Windows is supported and useful for early smoke tests. An Android build must work without Wine, third-party plug-ins or a network connection.
- Implement a musical interaction end to end. A note you draw must play, undo, survive reopening and appear in the export. Do not ship dummy controls to imply progress.
- Keep the C++20 engine buildable without Qt, an audio device or a plug-in SDK. QML displays state and sends edits; it never owns the session or schedules notes.
- No allocation, destruction of owned resources, locks, waits, I/O, logging or UI calls in the audio callback. Preallocate, bound the work and define overflow behavior. Reclaim retired state off the audio thread.
- Treat a drag as one undoable edit. Preserve the last good save. Pair schema changes with a migration test and a previous-version fixture.
- For timing changes, test different block sizes and boundary events. For UI changes, show desktop and touch layouts. Report exactly what ran, including device, audio route and buffer for latency claims. Mark untested platforms explicitly.
- Keep experiments optional. Do not commit credentials, commercial plug-ins, vendor installers or unlicensed assets. Record source and license for dependencies and artwork. Ayaori is GPL-3.0-only; see [LICENSE](LICENSE). Do not change the license on the owner's behalf.

Keep changes scoped. Update the design when a boundary changes and the roadmap when a check actually passes.
