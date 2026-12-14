# Rack hardware

The keyboard cap, power button and sliding latch, light pipes, materials, scene, camera,
and renders are original work for Ayaori, GPL-3.0-only. See the [license](../../../LICENSE).
The script imports the project's [graphite encoder](../../../KNOB.md)
studio from [make_knob.py](../../../make_knob.py). No downloaded models,
external textures, add-ons or DAW artwork are required.

The eleven transparent PNGs include press travel and latched states. Qt packs them
alongside the original 61-position encoder in [controls.qrc](../ui/controls.qrc).
The layout and dynamic scales, meters and graphs are painted live. The
finished 3D demo scene is a model source, **not** a screenshot of the GUI.

Rebuild from the repository root with Blender 4.3.2 and ImageMagick 7. Use
an empty output directory so hand-edited scenes are not overwritten:

```bash
out="$(mktemp -d)"
blender -t 3 -b --factory-startup --python-exit-code 1 \
  -P src/devices/artwork/bake.py -- "$out"
for name in power-{on,off}{,-down} sync-{on,off}{,-down} key-{up,latched,down}; do
  magick "$out/$name.png" -strip -define png:exclude-chunks=date,time \
    "PNG32:src/devices/artwork/$name.png"
done
```

Open `$out/ayaori-controls.blend` to edit the model. The same run produces
`ayaori-rack-hardware.png` and the isolated 160 × 160 button and 224 × 128
latch sources, and the 168 × 140 keycaps. Append `controls-only` after the
directory to bake just these assets without the demo scene, or `quick` after the directory to generate only a smaller
preview. Runtime builds need neither Blender nor ImageMagick.
