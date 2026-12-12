# Ayaori · graphite encoder

Original artwork for Ayaori. The model, renders, and supporting scripts are
licensed under GPL-3.0-only (see LICENSE). No external textures, fonts,
models, add-ons or plug-ins. Built in Blender 4.3.2 using Cycles on CPU.

## In the app

Only **ayaori-knob.png** is required at runtime: 1024 × 1024, sRGB, straight
alpha RGBA8. Decode once, outside the audio thread. Draw a single 128 × 128
cell; in Qt, for example, use the cell as the source rectangle. Do not rotate
the texture: the lighting is fixed and only the dial turns. Keep the
underlying audio parameter continuous; quantize only the on-screen readout.

    i = round(clamp(normalized, 0, 1) * 60)
    x = (i % 8) * 128
    y = floor(i / 8) * 128

Origin: top left. Indices 0, 30 and 60 point down-left, up and down-right.
Travel: 270° clockwise, in 4.5° steps. The last three cells are transparent.
The preview has a physical faceplate with graduations, not baked into the
atlas; add UI marks separately if appropriate.

## Edit and rebuild

After generating the scene, open **ayaori-knob.blend** and scrub frames 1–61. The animated parent is
“Travel  •  270°”. The studio lights, camera and mounting ring stay fixed.
The flutes are modeled geometry; the face has procedural radial tool marks.
The 80 flutes repeat exactly once per animation step so the grip stays stable.

To rebuild from source, run these in this directory with Blender 4.3.2,
ImageMagick 7, a POSIX shell and Python 3 (verification only):

    blender -b --factory-startup --python-exit-code 1 --python make_knob.py -- all
    sh pack.sh
    python3 verify.py

The generator **overwrites the .blend file**. Save manual edits separately.
Use model instead of all for just the scene, atlas for the scene and 61
transparent frames, hero for the standalone preview, or check for a fast
three-position proof. The batch packer reads frames/00.png to frames/60.png
and strips render metadata. The verifier checks the moving pointer angle,
border transparency and three unused cells.
