# Studio hardware · Blender sources

The four editable scenes in this directory are **Studio artist sources**,
not resources to ship with the application. Open them in Blender 4.3.2.
Each uses the original meshes, procedural materials, lights, camera and
Cycles CPU rig. No external textures, linked files, add-ons or plug-in
projects are needed. All four are original Ayaori artwork under
[GPL-3.0-only](../../LICENSE), as are the source generators.

| Scene | Purpose | Where to change the design |
| --- | --- | --- |
| [ayaori-knob.blend](ayaori-knob.blend) | Graphite encoder, 61 positions over 270° | Scrub frames 1–61. The socket and camera stay fixed. [Generator](../../make_knob.py) · [Atlas instructions](../../KNOB.md) |
| [ayaori-controls.blend](ayaori-controls.blend) | Transport cap, power key, sync latch and press positions | Toggle the relevant Console, Power or Sync latch collections for editing. [Generator](../../src/devices/artwork/bake.py) · [Bake instructions](../../src/devices/artwork/README.md) |
| [Ayaori-Bridge.blend](Ayaori-Bridge.blend) | Mixer fader | The movable assembly is in the Carriage collection. [Generator](../../branding/make_fader.py) |
| [A-Source.blend](A-Source.blend) | Rotor mark | Chassis, mechanism and lights are separate. [Generator](../../branding/make_mark.py) · [Export instructions](../../branding/README.md) |

## Production workflow

These are restored scene snapshots from the generators at
`569b0461833c4f8d1bcfe7cb7e9f4b1041b55371`. The rack opens in its
demonstration arrangement. Use its generator for the isolated camera
and travel of individual keys. The rack Sync latch is **not** the compact
format slider in the Export dialog; those are different controls.

For an exploratory change, save a copy elsewhere and render the current
camera with F12. For a repeatable production change, port the material
or geometry change back to the corresponding generator. Rebuild from
a scratch checkout of the project root and a new output directory:

```sh
out="$(mktemp -d)"
blender -b --factory-startup --python-exit-code 1 -P make_knob.py -- model
blender -b --factory-startup --python-exit-code 1 -P src/devices/artwork/bake.py -- "$out"
blender -b --factory-startup --python-exit-code 1 -P branding/make_fader.py -- "$out"
blender -b --factory-startup --python-exit-code 1 -P branding/make_mark.py -- "$out"
```

The encoder generator writes to the checkout root; use `atlas` rather
than `model` to render its frames, then follow the atlas instructions.
The other generators write to the output directory. Review silhouette,
lighting, press travel, lamp contrast and transparency before replacing
any runtime PNG. Do not copy scratch .blend1 backups or a user's file
history into this directory. Keep render paths relative and check the
finished files with auto-execution disabled.
