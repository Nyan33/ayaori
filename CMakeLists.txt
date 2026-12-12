cmake_minimum_required(VERSION 3.20)
project(Ayaori VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(ayaori_core
    automation.cpp
    engine.cpp
    project.cpp
    src/devices/codec.cpp
    src/devices/delay.cpp
    src/devices/digest.cpp
    src/devices/dynamics.cpp
    src/devices/equalizer.cpp
    src/devices/factory_bank.cpp
    src/devices/fx_dsp.cpp
    src/devices/player.cpp
    src/devices/room.cpp
    src/devices/sampler.cpp
    src/devices/soundfont.cpp
    src/devices/studies.cpp
)
configure_file(src/devices/tests/v2.ayaori v2.ayaori COPYONLY)
configure_file(src/devices/tests/v4.ayaori v4.ayaori COPYONLY)
configure_file(src/devices/tests/v4-slides.ayaori v4-slides.ayaori COPYONLY)
configure_file(v1.ayaori v1.ayaori COPYONLY)
add_executable(ayaori_test tests.cpp)
target_link_libraries(ayaori_test PRIVATE ayaori_core)
enable_testing()
add_test(NAME session_and_render COMMAND ayaori_test)
add_executable(automation_test automation_test.cpp)
target_link_libraries(automation_test PRIVATE ayaori_core)
add_test(NAME automation COMMAND automation_test)

function(add_device_test name)
    add_executable(device_${name} src/devices/tests/${name}.cpp)
    target_link_libraries(device_${name} PRIVATE ayaori_core)
    if(MINGW)
        target_link_options(device_${name} PRIVATE -static)
    endif()
    add_test(NAME device_${name} COMMAND device_${name})
endfunction()
add_device_test(routes)
add_device_test(bank)
add_device_test(sampler)
add_device_test(response)
add_device_test(equalizer)
add_device_test(echo)
add_device_test(sync)
add_device_test(utility)
add_device_test(compressor)
add_device_test(limiter)
add_device_test(room)
add_device_test(master)
add_device_test(codec)
add_device_test(history)
add_device_test(export)
add_device_test(realtime)
add_device_test(slides)
add_device_test(transport)
add_device_test(fx_catalog)
add_device_test(fx_slots)
add_device_test(fx_dsp)
add_device_test(fx_blend)
add_device_test(fx_tails)
add_device_test(fx_routes)
add_device_test(fx_projects)
add_device_test(fx_ten)

if(WIN32)
    enable_language(RC)
    add_executable(Ayaori WIN32 win32.cpp automation_dialog.rc)
    target_compile_definitions(Ayaori PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(Ayaori PRIVATE ayaori_core gdiplus winmm comdlg32 ole32)
    if(MINGW)
        target_link_options(Ayaori PRIVATE -static -municode)
        target_link_options(ayaori_test PRIVATE -static)
        target_link_options(automation_test PRIVATE -static)
    endif()
endif()

option(AYAORI_DEVICE_RACK "Build the Qt device rack and standalone audio lab" OFF)
if(AYAORI_DEVICE_RACK)
    add_subdirectory(src/devices/ui)
endif()
