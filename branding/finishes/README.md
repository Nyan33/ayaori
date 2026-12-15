# Studio · alternate hardware finishes

Original Ayaori art, [GPL-3.0-only](../../LICENSE). These are Cycles
renders of the same [encoder](../../make_knob.py), [rack
controls](../../src/devices/artwork/bake.py) and [bridge
fader](../make_fader.py) used in Classic. No Blender runtime is needed.
Classic and legacy Olive use the original plates. This directory contains
no voice or plug-in data.

Each finish has 61 encoder poses, three independent transport key
positions (up, latched, down), separate on/off and pressed states of
both the power key and sync latch, and a bridge fader. A host without
the additional resource bundle falls back to the original plates.
The separate compact Export slider retains its original press
states and uses a lamp mask rather than this rack's sync latch.

## Material recipe

Rebuild in Blender 4.3.2, Cycles CPU. Keep the existing lighting, camera,
geometry, frames and alpha. Set the following sRGB base colours (convert
to linear before assigning shader inputs). Columns are cap, key, liner,
boot, body, lamp, unlit lens and recess:

| Finish | Cap | Key | Liner | Boot | Body | Lamp | Unlit | Recess |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| midnight-navy | 405672 | 415974 | 304058 | 14243c | 172c41 | 72b5ff | 87919e | 0a1422 |
| blackout | 232326 | 26262b | 212127 | 111113 | 101014 | ff0a12 | 797a84 | 08090b |
| sakura-milk | e8bad1 | f2cada | ae8295 | 80566c | c69daf | ae124d | 997884 | 36202c |
| silver-desk | cadadc | dce8e7 | 779196 | 4c6368 | 91aab3 | 008a6b | 7d9293 | 202d32 |
| warm-ivory | e4d7b8 | eedfbd | af956d | 856344 | bcaa89 | a84209 | 92734c | 382815 |

Rack material (metallic/roughness): cap .63/.36, matte key .34/.47,
liner .55/.42, rubber .13/.55, base plate .27/.54, dark .25/.58,
silicone .09/.57 (liner tint), dim .17/.48, dead .21/.53. Indicator
.09/.41 with lamp emission .19 for light finishes or .65 for dark;
lens .04/.32 with emission .49 or 1.65 respectively. Fader steel uses
the cap tint at .81/.34, graphite the key at .26/.40, grip the boot
at .18/.51, recess .11/.58, stripe .07/.29 with emission .45 or 1.1.

Use 48 samples per pixel for the plates and 28 per encoder frame. Pack
the 128×128 encoder frames in row-major order (0–60) into an 8×8 RGBA
atlas; leave the last three cells transparent. Retain the original
dimensions of the 12 individual plates. Strip image metadata. The
Studio selector smoke checks the embedded resources, theme switching
and distinct press states; inspect both dark and light mixer captures
before replacing these files.
