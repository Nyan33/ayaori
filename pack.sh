#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
set -eu
cd "$(dirname "$0")"
set -- frames/[0-5][0-9].png frames/60.png
if [ "$#" != 61 ] || ! test -s frames/60.png; then
    echo "Expected 61 frames, 00.png through 60.png." >&2
    exit 1
fi
magick montage "$@" -background none -tile 8x8 -geometry 128x128+0+0 -strip PNG32:ayaori-knob.png
if [ -s ayaori-knob-preview.png ]; then
    magick mogrify -strip ayaori-knob-preview.png
fi
