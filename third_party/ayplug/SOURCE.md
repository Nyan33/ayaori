# Ayaori ABI 2 host subset

The [Ayaori plug-in SDK](https://github.com/Nyan33/ayaori-plugin-sdk)
supplies this subset under [GPL-3.0-only](LICENSE). The base is SDK 2.1
commit `5a90cd0a0908ace1704c2dcb1f4736444bb1851a`: catalog, host,
reference I/O, ABI 1/2 and editor v1. The processor ABI and editor v1
layout have not changed.

[SDK 2.2 source](https://github.com/Nyan33/ayaori-plugin-sdk/tree/12a94ca7a45fdad83fcd5638ef783a53709d3899) supplies the
following additional or updated files (same paths as the SDK):

- `media.cpp`, `media.hpp`, `reference/digest.hpp`
- `include/ayaori/ay_sha256.hpp` and `include/ayaori/aypreset.hpp`
- `include/ayaori/ay_editor_media_v1.h`, `ay_editor_bank_v1.h`,
  `ay_editor_state_v1.h` and the bank/state validation headers
  `aycheck_editor_bank_v1.h`, `aycheck_editor_state_v1.h` in that directory.

Studio's [portable data helper](../../portable/plugin_data.hpp) matches
the same SDK source's `include/ayaori/plugin_data.hpp`. The optional editor
services are separately negotiated. No example instrument, vendor DSP,
artwork, bank, executable module or AGPL plug-in header is included in
this subset. See the [host guide](../../desktop/AYPLUG.md) for user
controls, compatibility and test fixtures.
