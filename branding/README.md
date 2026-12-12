# Pickup

The straight-on mark is a miniature turntable in a graphite case with a
brushed arm and an amber cue switch. Its shape is repeated at the spindle.
The broad edge is horizontal; the rounded point faces down. No wordmark is
placed in the workspace.

All geometry, procedural materials, lighting and renders are original
(GPL-3.0-only). No external texture or plug-in is required.

```sh
blender --factory-startup -b -t 6 --python-exit-code 1 -P branding/make_mark.py -- /tmp/ayaori-brand
bash branding/pack.sh /tmp/ayaori-brand
```

The first command (Blender 4.3 / Cycles CPU) saves an editable scene and a
hero render plus transparent orthographic masters for the packer. Append
`proof` for a lower-resolution layout check only. The second command
(ImageMagick 7) updates the four baked resources and creates a size proof
beside the render. The application build needs neither tool.

* `B-Front.png` (768 px) supplies 40, 48, 64, 128 and 256 px.
* `B32-Front.png` and `B16-Front.png` (256 px each) are optical variants,
  not reductions of the hero shot. The former supplies 20, 24 and 32 px.
  The latter thickens the edge and drops the small switch for 16 px.
* The Windows resource embeds all nine frames. The studio also embeds the
  16, 32 and 256 px PNGs directly as Qt resources on all desktop platforms.

## Bridge

The mixer cap is its own editable model. The finger cups and grip cuts are
mesh profiles. A continuous amber insert remains centred over the rail's
value at any size. The console uses the orthographic, transparent photo, not
a 3D renderer on the audio thread. The encoder comes from [KNOB.md](../KNOB.md).

```sh
blender -b -t 4 -P branding/make_fader.py -- /tmp/ayaori-console
cp /tmp/ayaori-console/fader.png branding/fader.png
```

Blender saves the full-size product shot and editable scene next to the
128 × 192 px runtime image. Add `proof` to the Blender command for a
lower-sample review render only.
