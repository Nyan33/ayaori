#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# ImageMagick 7. The raster source is the straight-on transparent Blender render.
set -eu
dest="${1:?Supply the Blender output folder}"
here=$(cd "$(dirname "$0")" && pwd)
# Small masters adjust the geometry, not just the downsampling filter.
test "$(magick identify -format '%wx%h' "$dest/B-Front.png")" = 768x768
for s in 16 32; do
    test "$(magick identify -format '%wx%h' "$dest/B$s-Front.png")" = 256x256
done
for size in 16 20 24 32 40 48 64 128 256; do
    case "$size" in
        16) source_png="$dest/B16-Front.png" ;;
        20|24|32) source_png="$dest/B32-Front.png" ;;
        *) source_png="$dest/B-Front.png" ;;
    esac
    # Discard 1–2/255 Lanczos halos in empty corners without hardening the edge.
    magick "$source_png" -filter Lanczos -resize "${size}x$size" \
      -channel RGB -unsharp 0x0.72+0.65+0.01 +channel \
      -channel A -fx 'a<0.008?0:(a>0.992?1:a)' +channel -strip "PNG32:$dest/icon-$size.png"
done
cp "$dest/icon-256.png" "$here/ayaori.png"
cp "$dest/icon-16.png" "$here/ayaori-16.png"
cp "$dest/icon-32.png" "$here/ayaori-32.png"
magick "$dest"/icon-{256,128,64,48,40,32,24,20,16}.png -compress Zip "$here/ayaori.ico"

# An icon review sheet, not a mockup. The rightmost sample is intentionally
# nearest-neighbour enlarged to show the actual 16px silhouette, unretouched.
rows=()
for theme in night day; do
    if [[ $theme == night ]]; then
        bg='#191C20'; fg='#BCC2CA'
    else
        bg='#F2F1EE'; fg='#414852'
    fi
    args=(-size 900x216 "xc:$bg" -font DejaVu-Sans -pointsize 15 -fill "$fg")
    i=0
    for s in 16 32 64 128 16; do
        cx=$((90 + 180 * i))
        label="$s px"; width=$s
        if (( i == 4 )); then
            label='16 px  × 8'; width=128
        fi
        args+=('(' "$dest/icon-$s.png" -sample "${width}x$width" ')'
               -geometry "+$((cx-width/2))+$((91-width/2))" -composite
               -gravity North -annotate "$(printf '%+d+170' $((cx-450)))" "$label" -gravity NorthWest)
        i=$((i+1))
    done
    magick "${args[@]}" "$dest/$theme.png"
    rows+=("$dest/$theme.png")
done
magick "${rows[@]}" -append -strip "$dest/Ayaori-Sizes.png"
magick identify -format '%wx%h %m\n' "$here/ayaori.ico"
