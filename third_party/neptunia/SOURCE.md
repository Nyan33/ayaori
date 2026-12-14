# Neptunia source snapshot

Studio builds the **same DSP and Qt controls** as
[Neptunia 1.0.0](https://github.com/Nyan33/ayaori-neptunia/tree/dd1ccdd74ebbb90cef682c218cd255fec2f27848)
at commit `dd1ccdd74ebbb90cef682c218cd255fec2f27848`.
It does not load an executable from a user-controlled plug-in path.
No submodule, runtime download or network connection is required.

The upstream build definition, original notices, licenses, `dsp/` and
`ui/` are verbatim. Studio sets the upstream SDK-module and tests options
off, and enables the editor only for the Qt desktop. The standalone
module, SDK headers, validation tools and independent tests are not needed
in this host snapshot. To build those, use the standalone repository.

| Component | Upstream Git tree |
| --- | --- |
| DSP | `ea06a9f26070b73c8d334140dae15dbb7b6a8303` |
| Qt editor | `12ba62b3032afe9af7c91b5072cb7d06d616708a` |
| Optional `resources/neptunia` | `61a2ee020adf7fc1b5b71b6f9424d0e49b8911d7` |

Neptunia's original code is AGPL-3.0-only. See [LICENSE](LICENSE) and
[NOTICE](NOTICE); the host's GPL-3.0-only terms are separately recorded
in the root license. Supply matching source, notices and build scripts
when distributing a binary.

The optional decorations are **not embedded**. The four PNGs and their
own CC BY-SA 4.0 [terms](../../resources/neptunia/LICENSE-assets) and
[attribution](../../resources/neptunia/NOTICE) reside together under
`resources/neptunia` next to the executable. A clean desktop build with
`-DNEPTUNIA_ART_DIR=` omits this copy; the same controls still work with
vector graphics. Files from an older build are not deleted automatically.
