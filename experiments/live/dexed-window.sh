#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Test JUCE under the two no-GLX display profiles available to the ARM lab.
set -euo pipefail
export WINEARCH=win64 WINEDEBUG=fixme-all LIBGL_ALWAYS_SOFTWARE=true
export WINESERVER=/usr/lib/wine/wineserver64 WINELOADER=/usr/lib/wine/wine64
host="$PWD/workers/editor.exe"
plugin="$PWD/instrument/Dexed.vst3"
driver="$PWD/experiments/live"
test -f "$host" && test -f "$plugin/Contents/x86_64-win/Dexed.vst3"
probe() (
    local tag=$1
    export WINEPREFIX="$RUNNER_TEMP/ayaori-dexed-window-$tag"
    export WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree,mshtml='
    if [[ $tag == vulkan ]]; then
        local drivers=(/usr/share/vulkan/icd.d/lvp_icd*.json)
        [[ -s ${drivers[0]} ]] || return 2
        export VK_DRIVER_FILES="${drivers[0]}" VK_ICD_FILENAMES="${drivers[0]}"
        export WINE_D3D_CONFIG=renderer=vulkan
    else
        export WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree,mshtml,winevulkan='
    fi
    mkdir -m 700 "$WINEPREFIX" "wine-evidence/$tag" || return 2
    cd "wine-evidence/$tag" || return 2
    trap '"$WINESERVER" -k || true' EXIT
    timeout -k 10 270 xvfb-run -a -s '-screen 0 1024x768x24 -nolisten tcp -extension GLX' \
        bash -eu -o pipefail -c '
            xdpyinfo -queryExtensions > extensions.log
            if grep -qw GLX extensions.log; then exit 2; fi
            "$WINELOADER" "$1" "$2" --dexed-window > editor.log 2>&1
            grep -Fq "EDITOR_OK parameter=Mono_Mode " editor.log
            grep -Fq "REOPEN_OK normalized=1" editor.log
            grep -Fq "VST_VIEW_REMOVED cycle=2" editor.log
            grep -Fq "VST_HOST_CLOSED" editor.log
            test -s editor-before.bmp && test -s editor-after.bmp && test -s editor-reopened.bmp
            if [[ "$4" == gdi ]]; then
                mkdir duplex && cd duplex
                for run in control edit; do
                    python3 -B "$3/integrated.py" "$1" "$2" --dexed --mode "$run" --wine "$WINELOADER"
                done
                if [[ ${WINE_DESKTOP_CHECK:-false} == true ]]; then
                    timeout 30 "$WINESERVER" -w
                    mkdir ../desktop && cd ../desktop
                    python3 -B "$3/desktop_reference.py" "$1" "$2"
                fi
            fi
        ' _ "$host" "$plugin" "$driver" "$tag"
)
profiles=(gdi)
if [[ ${DEXED_COMPARE_VULKAN:-false} == true ]]; then profiles+=(vulkan); fi
for tag in "${profiles[@]}"; do
    result=0
    probe "$tag" || result=$?
    log="wine-evidence/$tag/editor.log"
    echo "$tag exit=$result" | tee -a wine-evidence/dexed-window.log
    if [[ -s "$log" ]]; then
        grep -E 'WIN32_|VST_|UI processor|DEXED_|EDITOR_|REOPEN_|Using the Vulkan renderer|Edit id=' "$log" \
            | tail -24 || true
    fi
done
# Require the exact profile used on Android. A Vulkan comparison, when
# requested, must also complete; record both statuses before failing.
grep -Fxq 'gdi exit=0' wine-evidence/dexed-window.log
test -s wine-evidence/gdi/duplex/duplex-control.json
test -s wine-evidence/gdi/duplex/duplex-edit.json
if [[ ${WINE_DESKTOP_CHECK:-false} == true ]]; then
    test -s wine-evidence/gdi/desktop/desktop.json
fi
if [[ ${DEXED_COMPARE_VULKAN:-false} == true ]]; then
    grep -Fq 'Using the Vulkan renderer.' wine-evidence/vulkan/editor.log
    grep -Fxq 'vulkan exit=0' wine-evidence/dexed-window.log
fi
