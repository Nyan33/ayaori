# Rotor

Three satin-finished sections surround a recessed amber detent. The
graphite case has a level top and a rounded point facing down. The icon
uses the straight-on view, not the angled studio photograph.

All geometry, procedural materials, lighting and renders are original
(GPL-3.0-only). No external texture or plug-in is required.

```sh
blender --factory-startup -b -t 6 --python-exit-code 1 -P branding/make_mark.py -- /tmp/ayaori-brand
bash branding/pack.sh /tmp/ayaori-brand
```

The first command (Blender 4.3 / Cycles CPU) saves an editable scene
(`A-Source.blend`), a preview and the 512 px orthographic, transparent
master `A-Front.png`. Append `proof` for a lower-resolution layout check only.
The second command (ImageMagick 7) updates the four baked resources and
creates a size proof beside the render. The build needs neither tool.

* The Windows resource embeds 16, 20, 24, 32, 40, 48, 64, 128 and 256 px.
* The studio also embeds the 16, 32 and 256 px PNGs directly as Qt resources
  on all desktop platforms.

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
