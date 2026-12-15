# SPDX-License-Identifier: GPL-3.0-only
target_sources(AyaoriStudio PRIVATE first_run_themes.cpp)

# Baked Cycles plates are part of Studio, not a dependency of the standalone
# rack. Enumerate the runtime assets; never glob artist files into the app.
set(plate_root "${CMAKE_CURRENT_LIST_DIR}/../branding/finishes")
foreach(finish IN ITEMS midnight-navy blackout sakura-milk silver-desk warm-ivory)
    set(plates)
    foreach(plate IN ITEMS key-up key-latched key-down dial fader
            power-off power-on power-off-down power-on-down
            sync-off sync-on sync-off-down sync-on-down)
        list(APPEND plates "${plate_root}/${finish}/${plate}.png")
    endforeach()
    string(REPLACE "-" "_" resource "${finish}")
    qt_add_resources(AyaoriStudio studio_hardware_${resource}
        PREFIX "/ayaori/finishes" BASE "${plate_root}" FILES ${plates})
endforeach()
