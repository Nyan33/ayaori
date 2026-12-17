find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Multimedia Concurrent)
add_library(studio_library STATIC folders.cpp preference_store.cpp discovery.cpp discovery_vst3.cpp library.cpp)
target_link_libraries(studio_library PUBLIC Qt6::Core Qt6::Concurrent)
target_compile_definitions(studio_library PRIVATE NOMINMAX)
target_sources(studio_library PRIVATE ../third_party/ayplug/catalog.cpp)
target_include_directories(studio_library PUBLIC ../third_party/ayplug/include/ayaori)
find_package(Threads REQUIRED)
add_executable(portable_data_test ../portable/test.cpp)
target_link_libraries(portable_data_test PRIVATE Threads::Threads)
add_test(NAME portable_data COMMAND portable_data_test "${CMAKE_CURRENT_BINARY_DIR}")
add_executable(portable_dialog_test ../portable/qt_test.cpp)
target_link_libraries(portable_dialog_test PRIVATE Qt6::Widgets)
add_test(NAME portable_dialog COMMAND portable_dialog_test)
set_tests_properties(portable_dialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 35)
add_executable(catalog_test catalog_test.cpp)
target_link_libraries(catalog_test PRIVATE studio_library)
add_test(NAME catalog_paths COMMAND catalog_test paths)
add_test(NAME catalog_persistence COMMAND catalog_test storage)

add_test(NAME catalog_discovery COMMAND catalog_test discover)
add_test(NAME catalog_vst3 COMMAND catalog_test vst3)
add_test(NAME catalog_async COMMAND catalog_test async)
add_test(NAME catalog_registry COMMAND catalog_test registry)

add_library(studio_native STATIC ay_runtime.cpp ay_media.cpp ../third_party/ayplug/host.cpp ../third_party/ayplug/media.cpp)
target_link_libraries(studio_native PUBLIC studio_library ayaori_core PRIVATE ${CMAKE_DL_LIBS})
target_compile_definitions(studio_native PRIVATE NOMINMAX)
add_executable(ay_runtime_test ay_runtime_test.cpp)
target_link_libraries(ay_runtime_test PRIVATE studio_native)
set(AYAORI_TEST_EFFECT_PACKAGE "" CACHE PATH "Optional independently built SDK PulseGate fixture")
set(AYAORI_TEST_EFFECT_PIN "" CACHE STRING "Independently verified SHA-256 for the fixture DSP")
if(AYAORI_TEST_EFFECT_PACKAGE AND AYAORI_TEST_EFFECT_PIN)
    add_executable(ay_effect_smoke ay_effect_smoke.cpp)
    target_link_libraries(ay_effect_smoke PRIVATE studio_native)
    add_test(NAME ay_effect_adapter COMMAND ay_effect_smoke
        "${AYAORI_TEST_EFFECT_PACKAGE}" "${AYAORI_TEST_EFFECT_PIN}")
endif()

set(AYAORI_TEST_NEPTUNIA_EFFECT "" CACHE PATH "Optional independently installed Neptunia 1.0 package")
set(AYAORI_TEST_NEPTUNIA_PIN "" CACHE STRING "Independently verified Neptunia DSP SHA-256")
if(AYAORI_TEST_NEPTUNIA_EFFECT AND AYAORI_TEST_NEPTUNIA_PIN)
    add_executable(ay_neptunia_chain ay_neptunia_chain.cpp)
    target_link_libraries(ay_neptunia_chain PRIVATE studio_native)
    add_test(NAME ay_neptunia_chain COMMAND ay_neptunia_chain
        "${AYAORI_TEST_NEPTUNIA_EFFECT}" "${AYAORI_TEST_NEPTUNIA_PIN}")
endif()
set(AYAORI_TEST_IVORY_PACKAGE "" CACHE PATH "Optional locally built Ivory Cart ABI2 package fixture")
if(AYAORI_TEST_IVORY_PACKAGE)
    add_executable(ay_media_test ay_media_test.cpp)
    target_link_libraries(ay_media_test PRIVATE studio_native Qt6::Widgets)
    add_test(NAME ay_media_bank COMMAND ay_media_test "${AYAORI_TEST_IVORY_PACKAGE}")
endif()


add_library(studio_sound STATIC sound.cpp live_monitor.cpp ay_preview.cpp)
target_include_directories(studio_sound PUBLIC ..)
target_link_libraries(studio_sound PUBLIC ayaori_core Qt6::Multimedia PRIVATE studio_native)
target_compile_definitions(studio_sound PUBLIC NOMINMAX)
add_executable(studio_live_ring_test live_ring_test.cpp)
target_link_libraries(studio_live_ring_test PRIVATE studio_sound)
add_test(NAME desktop_live_ring COMMAND studio_live_ring_test)
set_tests_properties(desktop_live_ring PROPERTIES TIMEOUT 20)
add_executable(studio_live_test live_test.cpp)
target_link_libraries(studio_live_test PRIVATE studio_sound)
add_test(NAME desktop_live_faults COMMAND studio_live_test)
set_tests_properties(desktop_live_faults PROPERTIES TIMEOUT 30)
add_executable(AyaoriStudio WIN32
    main.cpp window.cpp vst_track.cpp vst_smoke.cpp live_input.cpp live_smoke.cpp catalog_view.cpp catalog_actions.cpp kinu_editor.cpp kinu_region.cpp kinu_matrix.cpp kinu_fx_panel.cpp export_dialog.cpp slides.cpp signature.cpp browser.cpp preferences.cpp controls.cpp arrangement.cpp roll.cpp lanes.cpp mixer.cpp console.cpp analyzer.cpp smoke.cpp fx_smoke.cpp library_smoke.cpp kinu_smoke.cpp)
target_sources(AyaoriStudio PRIVATE project_browser.cpp project_missing.cpp
    project_browser_smoke.cpp project_storage_smoke.cpp project_transfer_smoke.cpp)
foreach(case IN ITEMS browser storage transfer)
    add_test(NAME desktop_project_${case} COMMAND AyaoriStudio --smoke-project-${case}
        "${CMAKE_CURRENT_BINARY_DIR}/proof-project-${case}")
    set_tests_properties(desktop_project_${case} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
endforeach()
# QOffscreenIntegration immediately cancels drag.exec(). Exercise Qt's
# platform drag loop on Linux when available, as in desktop_playlist_drop.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TARGET Qt6::QMinimalIntegrationPlugin)
    set_tests_properties(desktop_project_browser PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal:enable_fonts")
endif()
target_sources(AyaoriStudio PRIVATE neptunia_editor.cpp neptunia_smoke.cpp effect_editor.cpp fx_windows_smoke.cpp)
add_test(NAME desktop_neptunia COMMAND AyaoriStudio --smoke-neptunia "${CMAKE_CURRENT_BINARY_DIR}/proof-neptunia")
set_tests_properties(desktop_neptunia PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 150)
if(AYAORI_TEST_NEPTUNIA_EFFECT AND AYAORI_TEST_NEPTUNIA_PIN)
    add_test(NAME desktop_neptunia_ayplug COMMAND AyaoriStudio --smoke-neptunia
        "${CMAKE_CURRENT_BINARY_DIR}/proof-neptunia-ayplug"
        "${AYAORI_TEST_NEPTUNIA_EFFECT}" "${AYAORI_TEST_NEPTUNIA_PIN}")
    set_tests_properties(desktop_neptunia_ayplug PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 150)
endif()

target_include_directories(AyaoriStudio PRIVATE .. ../branding)
# The live diagnostic uses the engine's __FILE__-based assertions. Keep
# build-machine paths out of the shipped application and error messages.
if(NOT MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
    set_property(SOURCE live_smoke.cpp APPEND PROPERTY COMPILE_OPTIONS "-fmacro-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=desktop")
endif()
qt_add_resources(AyaoriStudio studio_icons
    PREFIX "/studio" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../branding"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/../branding/ayaori.png"
          "${CMAKE_CURRENT_SOURCE_DIR}/../branding/ayaori-16.png"
          "${CMAKE_CURRENT_SOURCE_DIR}/../branding/ayaori-32.png")
target_sources(AyaoriStudio PRIVATE startup.cpp)
target_sources(AyaoriStudio PRIVATE audio_clip_view.cpp audio_clip_smoke.cpp audio_editor.cpp audio_envelope.cpp)
add_test(NAME desktop_audio_clip COMMAND AyaoriStudio --smoke-audio-clip "${CMAKE_CURRENT_BINARY_DIR}/proof-audio-clip")
set_tests_properties(desktop_audio_clip PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
target_sources(AyaoriStudio PRIVATE project_info.cpp project_info_smoke.cpp)
target_sources(AyaoriStudio PRIVATE project_storage.cpp project_folder_dialog.cpp project_files.cpp)
add_test(NAME desktop_project_info COMMAND AyaoriStudio --smoke-project-info "${CMAKE_CURRENT_BINARY_DIR}/proof-project-info")
set_tests_properties(desktop_project_info PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 50)
include(first_run.cmake)
target_compile_definitions(AyaoriStudio PRIVATE AYAORI_VERSION="${PROJECT_VERSION}")
set(startup_art "${PROJECT_SOURCE_DIR}/branding/startup")
qt_add_resources(AyaoriStudio startup_art
    PREFIX "/startup" BASE "${startup_art}"
    FILES "${startup_art}/card.png" "${startup_art}/A-Base.png" "${startup_art}/A-Shuttle.png"
          "${startup_art}/A-Warp.png" "${startup_art}/A-Weft.png" "${startup_art}/A-Light.png"
          "${startup_art}/Manrope_400Regular.ttf" "${startup_art}/Manrope_700Bold.ttf"
          "${startup_art}/DMMono_400Regular.ttf" "${startup_art}/OFL-Manrope.txt" "${startup_art}/OFL-DM-Mono.txt")
option(AYAORI_PACKAGE_STARTUP_JINGLE "Copy the noncommercial startup sound beside Studio" ON)
if(AYAORI_PACKAGE_STARTUP_JINGLE)
    set(startup_audio "${PROJECT_SOURCE_DIR}/resources/startup")
    if(CMAKE_CONFIGURATION_TYPES)
        foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
            configure_file("${startup_audio}/Ayaori-Spark-Soft-Tail.wav" "${CMAKE_CURRENT_BINARY_DIR}/${config}/resources/startup/Ayaori-Spark-Soft-Tail.wav" COPYONLY)
            configure_file("${startup_audio}/NOTICE.md" "${CMAKE_CURRENT_BINARY_DIR}/${config}/resources/startup/NOTICE.md" COPYONLY)
        endforeach()
    else()
        configure_file("${startup_audio}/Ayaori-Spark-Soft-Tail.wav" "${CMAKE_CURRENT_BINARY_DIR}/resources/startup/Ayaori-Spark-Soft-Tail.wav" COPYONLY)
        configure_file("${startup_audio}/NOTICE.md" "${CMAKE_CURRENT_BINARY_DIR}/resources/startup/NOTICE.md" COPYONLY)
    endif()
endif()
target_sources(AyaoriStudio PRIVATE startup_smoke.cpp)
add_test(NAME desktop_startup COMMAND AyaoriStudio --smoke-startup
    "${CMAKE_CURRENT_BINARY_DIR}/proof-startup" "${AYAORI_PACKAGE_STARTUP_JINGLE}")
set_tests_properties(desktop_startup PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
target_sources(AyaoriStudio PRIVATE selector.cpp selector_smoke.cpp)
target_sources(AyaoriStudio PRIVATE note_selection.cpp)
target_sources(AyaoriStudio PRIVATE editor_view.cpp note_groups.cpp)
add_test(NAME desktop_selectors COMMAND AyaoriStudio --smoke-selectors "${CMAKE_CURRENT_BINARY_DIR}/proof-selectors")
set_tests_properties(desktop_selectors PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
set(ayaori_hardware "${PROJECT_SOURCE_DIR}/branding/hardware")
qt_add_resources(AyaoriStudio ayaori_hardware_art
    PREFIX "/ayaori/hardware" BASE "${ayaori_hardware}"
    FILES
        "${ayaori_hardware}/combo-up.png"
        "${ayaori_hardware}/combo-open.png"
        "${ayaori_hardware}/combo-down.png"
        "${ayaori_hardware}/popup.png"
        "${ayaori_hardware}/row-hover.png"
        "${ayaori_hardware}/row-selected.png"
        "${ayaori_hardware}/row-down.png"
        "${ayaori_hardware}/format-off.png"
        "${ayaori_hardware}/format-on.png"
        "${ayaori_hardware}/format-off-down.png"
        "${ayaori_hardware}/format-on-down.png")
qt_add_resources(AyaoriStudio mixer_art
    PREFIX "/ayaori/mixer" BASE "${CMAKE_CURRENT_SOURCE_DIR}/art/mixer"
    FILES art/mixer/jack-free.png art/mixer/jack-linked.png
          art/mixer/jack-source.png art/mixer/jack-down.png)
qt_add_resources(AyaoriStudio console_art
    PREFIX "/console" BASE "${CMAKE_CURRENT_SOURCE_DIR}/.."
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/../ayaori-knob.png"
          "${CMAKE_CURRENT_SOURCE_DIR}/../branding/fader.png")
if(WIN32)
    target_sources(AyaoriStudio PRIVATE ../branding/ayaori.rc)
endif()
neptunia_copy_art(AyaoriStudio)
target_sources(AyaoriStudio PRIVATE export_smoke.cpp)
add_test(NAME desktop_export_ui COMMAND AyaoriStudio --smoke-export "${CMAKE_CURRENT_BINARY_DIR}/proof-export")
set_tests_properties(desktop_export_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 65)
add_library(studio_export STATIC output_codec.cpp output_tags.cpp bounce.cpp)
target_include_directories(studio_export PUBLIC ..)
target_compile_definitions(studio_export PRIVATE NOMINMAX)
target_link_libraries(studio_export PUBLIC ayaori_core Qt6::Core)
add_executable(studio_bounce_test bounce_test.cpp)
target_link_libraries(studio_bounce_test PRIVATE studio_export)
add_test(NAME desktop_export_matrix COMMAND studio_bounce_test)
target_link_libraries(AyaoriStudio PRIVATE studio_export neptunia_ui studio_native studio_library studio_sound ayaori_core ayaori_rack Qt6::Widgets Qt6::Multimedia Qt6::Concurrent)
target_compile_definitions(AyaoriStudio PRIVATE NOMINMAX)
if(TARGET ayaori-vst3-worker)
    add_dependencies(AyaoriStudio ayaori-vst3-worker)
    add_custom_command(TARGET AyaoriStudio POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:ayaori-vst3-worker>" "$<TARGET_FILE_DIR:AyaoriStudio>")
endif()
set(AYAORI_TEST_VST3_INSTRUMENT "" CACHE PATH "Optional local Dexed VST3 fixture")
set(AYAORI_TEST_VST3_EFFECT "" CACHE PATH "Optional local external stereo effect fixture")
if(TARGET ayaori-vst3-worker AND AYAORI_TEST_VST3_INSTRUMENT)
    add_test(NAME desktop_live_dexed COMMAND studio_live_test
        "$<TARGET_FILE:ayaori-vst3-worker>" "${AYAORI_TEST_VST3_INSTRUMENT}" "${CMAKE_BINARY_DIR}/v1.ayaori")
    set_tests_properties(desktop_live_dexed PROPERTIES TIMEOUT 40)
    add_test(NAME desktop_vst3 COMMAND AyaoriStudio --smoke-vst
        "${CMAKE_CURRENT_BINARY_DIR}/proof-vst3" "${AYAORI_TEST_VST3_INSTRUMENT}" "${AYAORI_TEST_VST3_EFFECT}")
    set_tests_properties(desktop_vst3 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 150)
endif()
add_test(NAME desktop_kinu COMMAND AyaoriStudio --smoke-kinu "${CMAKE_CURRENT_BINARY_DIR}/proof-kinu")
set_tests_properties(desktop_kinu PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
add_test(NAME desktop_kinu_viewport COMMAND AyaoriStudio --smoke-kinu "${CMAKE_CURRENT_BINARY_DIR}/proof-kinu-viewport")
set_tests_properties(desktop_kinu_viewport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;AYAORI_SMOKE_VIEWPORT=1" TIMEOUT 90)
add_test(NAME desktop_library COMMAND AyaoriStudio --smoke-library "${CMAKE_CURRENT_BINARY_DIR}/proof-library")
set_tests_properties(desktop_library PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
target_sources(AyaoriStudio PRIVATE transport_smoke.cpp)
add_test(NAME desktop_transport COMMAND AyaoriStudio --smoke-transport "${CMAKE_CURRENT_BINARY_DIR}/proof-transport")
set_tests_properties(desktop_transport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)

target_sources(AyaoriStudio PRIVATE control_smoke.cpp)
add_test(NAME desktop_controls COMMAND AyaoriStudio --smoke-controls "${CMAKE_CURRENT_BINARY_DIR}/proof-controls")
set_tests_properties(desktop_controls PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
target_sources(AyaoriStudio PRIVATE mixer_smoke.cpp)
add_test(NAME desktop_mixer COMMAND AyaoriStudio --smoke-mixer "${CMAKE_CURRENT_BINARY_DIR}/proof-mixer")
set_tests_properties(desktop_mixer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
target_sources(AyaoriStudio PRIVATE chrome_smoke.cpp)
add_test(NAME desktop_chrome COMMAND AyaoriStudio --smoke-chrome "${CMAKE_CURRENT_BINARY_DIR}/proof-chrome")
set_tests_properties(desktop_chrome PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
add_test(NAME desktop_fx COMMAND AyaoriStudio --smoke-fx "proof-fx")
set_tests_properties(desktop_fx PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
add_test(NAME desktop_fx_windows COMMAND AyaoriStudio --smoke-fx-windows "proof-fx-windows")
set_tests_properties(desktop_fx_windows PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
add_test(NAME desktop_fx_viewport COMMAND AyaoriStudio --smoke-fx "proof-viewport")
set_tests_properties(desktop_fx_viewport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;AYAORI_SMOKE_VIEWPORT=1" TIMEOUT 90)
add_test(NAME desktop_slides COMMAND AyaoriStudio --smoke-slides "${CMAKE_CURRENT_BINARY_DIR}/proof-slides")
set_tests_properties(desktop_slides PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
add_test(NAME desktop_workflow COMMAND AyaoriStudio --smoke "${CMAKE_CURRENT_BINARY_DIR}/proof")
set_tests_properties(desktop_workflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)

add_executable(studio_audio_test audio_test.cpp)
target_include_directories(studio_audio_test PRIVATE ..)
target_link_libraries(studio_audio_test PRIVATE studio_sound)
target_compile_definitions(studio_audio_test PRIVATE NOMINMAX)
add_test(NAME desktop_audio COMMAND studio_audio_test)
set_tests_properties(desktop_audio PROPERTIES WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

target_sources(AyaoriStudio PRIVATE roll_tools.cpp roll_navigation.cpp phrase.cpp scale_smoke.cpp)
add_executable(studio_scale_test scale_test.cpp)
add_test(NAME desktop_scales COMMAND studio_scale_test)

add_test(NAME desktop_scale_workflow COMMAND AyaoriStudio --smoke-scale "${CMAKE_CURRENT_BINARY_DIR}/proof-scale")
set_tests_properties(desktop_scale_workflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)

target_sources(AyaoriStudio PRIVATE playlist_smoke.cpp timeline.cpp timeline_smoke.cpp clip_selection.cpp)
target_sources(AyaoriStudio PRIVATE ay_host.cpp ay_host_effect.cpp ay_host_media.cpp ay_editor.cpp kinu_factory.cpp ay_smoke.cpp)
add_executable(studio_playlist_test playlist_test.cpp)
target_link_libraries(studio_playlist_test PRIVATE studio_sound)
add_test(NAME desktop_playlist_audio COMMAND studio_playlist_test)
set_tests_properties(desktop_playlist_audio PROPERTIES WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")

target_sources(AyaoriStudio PRIVATE session_smoke.cpp)
add_test(NAME desktop_session COMMAND AyaoriStudio --smoke-session "${CMAKE_CURRENT_BINARY_DIR}/proof-session")
set_tests_properties(desktop_session PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
add_test(NAME desktop_session_viewport COMMAND AyaoriStudio --smoke-session "${CMAKE_CURRENT_BINARY_DIR}/proof-session-viewport")
set_tests_properties(desktop_session_viewport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;AYAORI_SMOKE_VIEWPORT=1" TIMEOUT 90)

target_sources(AyaoriStudio PRIVATE phrase_smoke.cpp piano_range_smoke.cpp)
add_test(NAME desktop_piano_range COMMAND AyaoriStudio --smoke-piano-range "${CMAKE_CURRENT_BINARY_DIR}/proof-piano-range")
set_tests_properties(desktop_piano_range PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
add_test(NAME desktop_timeline COMMAND AyaoriStudio --smoke-timeline "${CMAKE_CURRENT_BINARY_DIR}/proof-timeline")
set_tests_properties(desktop_timeline PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 150)
add_test(NAME desktop_phrase COMMAND AyaoriStudio --smoke-phrase "${CMAKE_CURRENT_BINARY_DIR}/proof-phrase")
set_tests_properties(desktop_phrase PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)

target_sources(AyaoriStudio PRIVATE icon_smoke.cpp)
foreach(dpi IN ITEMS 1 1.25 1.5 1.75 2)
    add_test(NAME desktop_icons_${dpi} COMMAND AyaoriStudio --smoke-icons "${CMAKE_CURRENT_BINARY_DIR}/proof-icons-${dpi}")
    set_tests_properties(desktop_icons_${dpi} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=${dpi}" TIMEOUT 90)
endforeach()

add_executable(studio_timeline_view_test timeline_view_test.cpp)
add_test(NAME desktop_timeline_view COMMAND studio_timeline_view_test)

# Keep the fixture out of the production module search path and deployment.
if(WIN32 OR (CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    if(WIN32)
        set(ay_target windows-x86_64)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
        set(ay_target linux-arm64)
    else()
        set(ay_target linux-x86_64)
    endif()
    add_executable(ay_preview_test ay_preview_test.cpp)
    target_link_libraries(ay_preview_test PRIVATE studio_sound studio_native)
    add_library(ay_test_probe MODULE tests/ay_probe.cpp)
    target_include_directories(ay_test_probe PRIVATE ../third_party/ayplug/include/ayaori)
    set_target_properties(ay_test_probe PROPERTIES PREFIX "" OUTPUT_NAME "Probe"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test-modules"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test-modules")
    add_test(NAME desktop_ayplug COMMAND "${CMAKE_COMMAND}"
        "-DMODULE=$<TARGET_FILE:ay_test_probe>" "-DCORE=$<TARGET_FILE:ay_runtime_test>"
        "-DLIVE=$<TARGET_FILE:ay_preview_test>"
        "-DSTUDIO=$<TARGET_FILE:AyaoriStudio>" "-DTARGET=${ay_target}"
        "-DROOT=${CMAKE_CURRENT_BINARY_DIR}/proof-ayplug"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/ayplug.cmake")
    set_tests_properties(desktop_ayplug PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 150)
    # Offscreen cannot deliver platform drags. Use an independently pinned
    # test-only instrument, never an installed plug-in or a fabricated row.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TARGET Qt6::QMinimalIntegrationPlugin)
        add_test(NAME desktop_playlist_drop COMMAND "${CMAKE_COMMAND}"
            "-DMODULE=$<TARGET_FILE:ay_test_probe>" "-DSTUDIO=$<TARGET_FILE:AyaoriStudio>"
            "-DTARGET=${ay_target}" "-DROOT=${CMAKE_CURRENT_BINARY_DIR}/drop-proof" -DDROP=ON
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/ayplug.cmake")
        set_tests_properties(desktop_playlist_drop PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal:enable_fonts" TIMEOUT 60)
    endif()
endif()

include(tests/ay_banks.cmake)
