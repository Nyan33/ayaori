find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Multimedia Concurrent)
add_executable(AyaoriStudio WIN32
    main.cpp window.cpp export_dialog.cpp slides.cpp cursors.cpp signature.cpp browser.cpp preferences.cpp controls.cpp arrangement.cpp roll.cpp lanes.cpp mixer.cpp console.cpp analyzer.cpp sound.cpp smoke.cpp fx_smoke.cpp)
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
target_link_libraries(AyaoriStudio PRIVATE ayaori_core ayaori_rack Qt6::Widgets Qt6::Multimedia Qt6::Concurrent)
target_compile_definitions(AyaoriStudio PRIVATE NOMINMAX)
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
