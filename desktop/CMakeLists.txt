find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Multimedia Concurrent)
add_library(studio_library STATIC folders.cpp preference_store.cpp discovery.cpp library.cpp)
target_link_libraries(studio_library PUBLIC Qt6::Core Qt6::Concurrent)
target_compile_definitions(studio_library PRIVATE NOMINMAX)
add_executable(catalog_test catalog_test.cpp)
target_link_libraries(catalog_test PRIVATE studio_library)
add_test(NAME catalog_paths COMMAND catalog_test paths)
add_test(NAME catalog_persistence COMMAND catalog_test storage)

add_test(NAME catalog_discovery COMMAND catalog_test discover)
add_test(NAME catalog_async COMMAND catalog_test async)
add_test(NAME catalog_registry COMMAND catalog_test registry)

add_executable(AyaoriStudio WIN32
    main.cpp window.cpp catalog_view.cpp catalog_actions.cpp kinu_editor.cpp kinu_region.cpp kinu_matrix.cpp kinu_fx_panel.cpp export_dialog.cpp slides.cpp cursors.cpp signature.cpp browser.cpp preferences.cpp controls.cpp arrangement.cpp roll.cpp lanes.cpp mixer.cpp console.cpp analyzer.cpp sound.cpp smoke.cpp fx_smoke.cpp library_smoke.cpp kinu_smoke.cpp)
target_include_directories(AyaoriStudio PRIVATE .. ../branding)
qt_add_resources(AyaoriStudio studio_icons
    PREFIX "/studio" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../branding"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/../branding/ayaori.png"
          "${CMAKE_CURRENT_SOURCE_DIR}/../branding/ayaori-16.png"
          "${CMAKE_CURRENT_SOURCE_DIR}/../branding/ayaori-32.png")
qt_add_resources(AyaoriStudio console_art
    PREFIX "/console" BASE "${CMAKE_CURRENT_SOURCE_DIR}/.."
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/../ayaori-knob.png"
          "${CMAKE_CURRENT_SOURCE_DIR}/../branding/fader.png")
if(WIN32)
    target_sources(AyaoriStudio PRIVATE ../branding/ayaori.rc)
endif()
target_link_libraries(AyaoriStudio PRIVATE studio_library ayaori_core ayaori_rack Qt6::Widgets Qt6::Multimedia Qt6::Concurrent)
target_compile_definitions(AyaoriStudio PRIVATE NOMINMAX)
add_test(NAME desktop_kinu COMMAND AyaoriStudio --smoke-kinu "${CMAKE_CURRENT_BINARY_DIR}/proof-kinu")
set_tests_properties(desktop_kinu PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
add_test(NAME desktop_kinu_viewport COMMAND AyaoriStudio --smoke-kinu "${CMAKE_CURRENT_BINARY_DIR}/proof-kinu-viewport")
set_tests_properties(desktop_kinu_viewport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;AYAORI_SMOKE_VIEWPORT=1" TIMEOUT 90)
add_test(NAME desktop_library COMMAND AyaoriStudio --smoke-library "${CMAKE_CURRENT_BINARY_DIR}/proof-library")
set_tests_properties(desktop_library PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
add_test(NAME desktop_fx COMMAND AyaoriStudio --smoke-fx "proof-fx")
set_tests_properties(desktop_fx PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
add_test(NAME desktop_fx_viewport COMMAND AyaoriStudio --smoke-fx "proof-viewport")
set_tests_properties(desktop_fx_viewport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;AYAORI_SMOKE_VIEWPORT=1" TIMEOUT 90)
add_test(NAME desktop_slides COMMAND AyaoriStudio --smoke-slides "${CMAKE_CURRENT_BINARY_DIR}/proof-slides")
set_tests_properties(desktop_slides PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
add_test(NAME desktop_workflow COMMAND AyaoriStudio --smoke "${CMAKE_CURRENT_BINARY_DIR}/proof")
set_tests_properties(desktop_workflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)

add_executable(studio_audio_test audio_test.cpp sound.cpp)
target_include_directories(studio_audio_test PRIVATE ..)
target_link_libraries(studio_audio_test PRIVATE ayaori_core Qt6::Multimedia)
target_compile_definitions(studio_audio_test PRIVATE NOMINMAX)
add_test(NAME desktop_audio COMMAND studio_audio_test)
set_tests_properties(desktop_audio PROPERTIES WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
