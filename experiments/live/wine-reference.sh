#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Only a reference for diagnosing Wine rendering. Not an Android success.
set -euo pipefail
export WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree,mshtml='
export WINEARCH=win64 WINEDEBUG=fixme-all LIBGL_ALWAYS_SOFTWARE=true
export WINELOADER=/usr/lib/wine/wine64 WINESERVER=/usr/lib/wine/wineserver64
host="$PWD/workers/editor.exe"
driver="$PWD/experiments/live/integrated.py"
plugin="$PWD/control/note-expression-synth.vst3"
test -x "$WINELOADER" && test -x "$WINESERVER"
test -f "$host" && test -f "$plugin/Contents/x86_64-win/note-expression-synth.vst3"
mkdir -p wine-evidence
"$WINELOADER" --version | tee wine-evidence/version.log
probe() (
    local tag=$1 option=$2
    export WINEPREFIX="$RUNNER_TEMP/ayaori-wine-$tag"
    if [[ $tag == vulkan ]]; then
        local drivers=(/usr/share/vulkan/icd.d/lvp_icd*.json)
        [[ -s ${drivers[0]} ]] || return 2
        export VK_DRIVER_FILES="${drivers[0]}" VK_ICD_FILENAMES="${drivers[0]}"
        export WINE_D3D_CONFIG=renderer=vulkan
    fi
    mkdir -m 700 "$WINEPREFIX"
    mkdir "wine-evidence/$tag"
    cd "wine-evidence/$tag"
    trap '"$WINESERVER" -k || true' EXIT
    timeout -k 10 280 xvfb-run -a -s "-screen 0 640x480x24 -nolisten tcp $option GLX" \
        bash -eu -o pipefail -c '
            xdpyinfo -queryExtensions > extensions.log
            grep -E "GLX|dimensions:|depth of root window" extensions.log
            if [[ "$1" == with-glx ]]; then
                grep -qw GLX extensions.log
                glxinfo -B > gpu.log
                cat gpu.log
            elif grep -qw GLX extensions.log; then
                echo "GLX not actually disabled" >&2
                exit 2
            fi
            "$WINELOADER" "$2" "$3" > editor.log 2>&1
            if [[ "$1" == vulkan ]]; then
                mkdir duplex && cd duplex
                for run in control edit; do
                    python3 -B "$4" "$2" "$3" --mode "$run" --wine "$WINELOADER"
                done
                if [[ ${WINE_DESKTOP_CHECK:-false} == true ]]; then
                    timeout 30 "$WINESERVER" -w
                    mkdir ../desktop && cd ../desktop
                    python3 -B "$(dirname "$4")/desktop_reference.py" "$2" "$3"
                fi
            fi
        ' _ "$tag" "$host" "$plugin" "$driver"
)
# Collect all results even if one of the Win32 calls fails. Do not mask
# infrastructure failure or a missing log as evidence of any graphics issue.
for tag in with-glx without-glx vulkan; do
    option=+extension
    if [[ $tag != with-glx ]]; then option=-extension; fi
    result=0
    probe "$tag" "$option" || result=$?
    log="wine-evidence/$tag/editor.log"
    echo "$tag exit=$result" | tee -a wine-evidence/probes.log
    if [[ -s "$log" ]]; then
        grep -E 'WIN32_|VST_STAGE|VST_VIEW|UI processor|EDITOR_|:err:.*(d2d|d3d|glx|opengl)' "$log" \
            | tail -25 || true
    fi
done
# GLX-off is a negative comparison, not a required pass. The positive
# control must draw, register the gesture and confirm the parameter.
grep -Fxq 'with-glx exit=0' wine-evidence/probes.log
grep -Fq 'WIN32_WINDOW_OK ' wine-evidence/with-glx/editor.log
grep -Fq 'EDITOR_OK parameter=' wine-evidence/with-glx/editor.log
grep -Fq 'REOPEN_OK normalized=1' wine-evidence/with-glx/editor.log
grep -Fq 'VST_VIEW_REMOVED cycle=2' wine-evidence/with-glx/editor.log
test -s wine-evidence/without-glx/editor.log
grep -Fq 'Using the Vulkan renderer.' wine-evidence/vulkan/editor.log
grep -Fxq 'vulkan exit=0' wine-evidence/probes.log
test -s wine-evidence/vulkan/duplex/duplex-control.json
test -s wine-evidence/vulkan/duplex/duplex-edit.json
if [[ ${WINE_DESKTOP_CHECK:-false} == true ]]; then
    test -s wine-evidence/vulkan/desktop/desktop.json
fi
