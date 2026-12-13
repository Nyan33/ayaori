# Ayaori native instrument · ABI 1

**Only first-party, explicitly trusted local builds.** An .ayplug is a directory,
not a universal binary or a VST. Each package contains a fixed manifest.json,
one target-specific module, and optional Resources. Host and module must share
OS, target ABI, pointer size, calling convention (platform C), IEEE binary32
and natural struct alignment. The manifest is build metadata, not a signature.
The caller supplies the expected SHA-256 from a separate trusted build record;
never accept a package's own assertion as proof. Loading native code is not
sandboxing. Never scan folders or load a module named in a song or URL.

## Contract

* Call the one exported symbol ayaori_plugin(1). On mismatch return NULL.
  ABI 1 is frozen, including structure sizes; additions require a new version.
  Entry and descriptor data are read-only and valid until unload. All strings
  are terminated UTF-8. No exceptions or objects cross the C boundary.
* One owner per instance. create takes 8000…192000 integer Hz. Destroy every
  instance before unloading. All calls except render and reset run outside
  the callback with exclusive access. Prepare and retire snapshots off-thread.
  Do not read UI data while a renderer is writing parameters.
* render overwrites a non-null stereo interleaved float buffer, 1…256 frames,
  and accepts 0…256 sorted events. Split larger blocks upstream, rebase
  offsets and avoid more than 256 simultaneous events. Every event is applied
  **before** its indicated frame. Off precedes On at the same sample when
  reusing a channel. Intervals are half-open. An invalid batch returns
  AY_INVALID before changing the device; silence replaces valid-length output.
  If a chip command queue overflows, return AY_BUSY, reset voices and silence
  that block. Do not retry on the audio thread. No callback allocation,
  destruction, blocking, file IO, logging, UI or locks.
* Hardware lanes are monophonic. Use placement-unique nonzero 32-bit IDs,
  not just the note's ID. A new On takes that lane. Stale Off and Glide
  cannot affect the replacement. Glide is a linear absolute MIDI target over
  duration frames, starting at current pitch, no envelope restart. Carry
  duration across blocks. Respect the lane's pitch flag; quantisation and
  mode-specific limitations are documented per instrument. Compute duration
  from the two tempo-mapped sample boundaries in the sequencer. Panic clears
  all voices and filter history immediately but keeps patch settings.
* Parameter identity is (module ID, lane, parameter ID); never use array
  order. Lane mask zero means AY_GLOBAL, not broadcast. Automate only
  AY_AUTOMATE parameters at sample offsets. Integer controls reject fractional
  values. Raw register writes use AY_GLOBAL and a documented address; they
  bypass the musical driver. Avoid mixing a raw stream with managed voices.
* set, patch, sample and load are offline edits. They reset sounding state.
  save(NULL,0) returns required bytes; save returns zero on short buffer.
  The state represents patch settings and sample bytes, **not** a transport
  checkpoint. It must not depend on host paths, pointer size or sample rate.
  Load failure preserves the previous state. Recreate transport state by
  replay, or explicitly reset when discontinuities are desired.
* ABI 1 never embeds a C++ editor pointer. Controls are drawn by the host
  from public lane/parameter/patch descriptors; this keeps the audio module
  independent of Qt and prevents mismatched allocators across boundaries.
