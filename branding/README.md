# Loom

Two independent rounded ribbons pass above and below each other to form
the initial of Ayaori (綾織り, twill). The graphite backplate has a level
top edge and a single downward point. No wordmark is placed on the desk.

Original Blender geometry, procedural lighting, and rendered textures:
GPL-3.0-only, as for the project. Nothing to download or link into Blender.

```sh
blender -b -t 4 -P branding/make_mark.py -- /tmp/ayaori-brand
bash branding/pack.sh /tmp/ayaori-brand
```

Blender 4.3 / Cycles CPU. The first command saves an editable scene,
the angled studio view and a 1024 px orthographic, transparent PNG.
For a quick layout render only, add `proof` at the end of the command.
The second command uses ImageMagick 7 to create the checked-in Windows
multi-frame ICO and desktop PNGs, as well as a size proof next to the
render. Sizes from 16 through 32 px have a slightly thicker warm rim to
separate the icon from dark taskbars. Desktop builds use the baked files,
so neither Blender nor ImageMagick is required to build the application.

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
