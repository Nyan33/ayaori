# Ayaori ABI2 host subset

The [Ayaori plug-in SDK 2.1 source](https://github.com/Nyan33/ayaori-plugin-sdk/tree/5a90cd0a0908ace1704c2dcb1f4736444bb1851a)
at commit `5a90cd0a0908ace1704c2dcb1f4736444bb1851a` supplies these files
unchanged under [GPL-3.0-only](LICENSE): `catalog.cpp`, `catalog.hpp`,
`host.cpp`, `host.hpp`, the headers in `include/ayaori` and the digest and
I/O helpers in `reference`. No example instrument, vendor DSP, graphics
or executable module is included.

The SDK queries optional keys and telemetry from the approved processor.
The editor is a separate Studio permission, not an automatic SDK load.
See the [host guide](../../desktop/AYPLUG.md) for supported instruments.
