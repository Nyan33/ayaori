# SPDX-License-Identifier: AGPL-3.0-only
cmake_minimum_required(VERSION 3.20)
project(Neptunia VERSION 1.0.0 LANGUAGES CXX)

set(_standalone OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(_standalone ON)
endif()
option(NEPTUNIA_BUILD_PLUGIN "Build the native AyPlug 2 effect" "${_standalone}")
option(NEPTUNIA_BUILD_TESTS "Build local Neptunia verification targets" "${_standalone}")
option(NEPTUNIA_BUILD_UI "Build the optional Qt 6 editor for a host" OFF)
option(NEPTUNIA_INSTALLED_SDK "Require an installed AyPlug 2 SDK instead of the bundled headers" OFF)
set(NEPTUNIA_SDK_SOURCE "" CACHE PATH "Optional trusted SDK 2 source for the live module integration test")
set(_art "")
if(_standalone AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/neptunia/LICENSE-assets")
    set(_art "${CMAKE_CURRENT_SOURCE_DIR}/resources/neptunia")
endif()
set(NEPTUNIA_ART_DIR "${_art}" CACHE PATH "Optional directory of separately licensed runtime PNGs")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
    add_compile_options(/utf-8 /permissive-)
endif()

# The DAW and loadable module must use exactly this library.
add_library(neptunia_dsp STATIC dsp/neptunia.hpp dsp/neptunia.cpp)
set_target_properties(neptunia_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(neptunia_dsp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/dsp")
target_compile_features(neptunia_dsp PUBLIC cxx_std_20)

# Optional external decoration. Never require resource compilation or ship
# production inputs with a plug-in. A host invokes this in the target's directory.
function(neptunia_copy_art target)
    if(NOT NEPTUNIA_ART_DIR)
        return()
    endif()
    if(NOT TARGET "${target}")
        message(FATAL_ERROR "No executable target named ${target}")
    endif()
    set(files)
    foreach(file shell.png encoder.png switch.png key.png LICENSE-assets NOTICE)
        set(path "${NEPTUNIA_ART_DIR}/${file}")
        if(NOT EXISTS "${path}" OR IS_SYMLINK "${path}" OR IS_DIRECTORY "${path}")
            message(FATAL_ERROR "Missing independent runtime asset or license: ${file}")
        endif()
        list(APPEND files "${path}")
    endforeach()
    set(dest "$<TARGET_FILE_DIR:${target}>/resources/neptunia")
    add_custom_command(TARGET "${target}" POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${dest}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${files} "${dest}" VERBATIM)
endfunction()

if(NEPTUNIA_BUILD_UI)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
    add_library(neptunia_ui STATIC ui/editor.cpp ui/editor.hpp)
    target_link_libraries(neptunia_ui PUBLIC neptunia_dsp Qt6::Widgets)
endif()

if(NEPTUNIA_BUILD_PLUGIN)
    if(NOT TARGET Ayaori::SDK)
        if(NEPTUNIA_INSTALLED_SDK)
            find_package(AyaoriSDK 2 REQUIRED CONFIG)
        else()
            include(sdk/vendor/lib/cmake/AyaoriSDK/AyaoriSDKConfig.cmake)
        endif()
    endif()
    ayaori_add_plugin(Neptunia ID org.ayaori.neptunia NAME Neptunia VENDOR Ayaori
        VERSION "${PROJECT_VERSION}" ROLE effect MIDI SOURCES sdk/plugin.cpp)
    target_compile_definitions(Neptunia PRIVATE NEPTUNIA_VERSION="${PROJECT_VERSION}")
    target_link_libraries(Neptunia PRIVATE neptunia_dsp)
    set(pkg "$<TARGET_GENEX_EVAL:Neptunia,$<TARGET_PROPERTY:Neptunia,AYAORI_PACKAGE>>")
    add_custom_command(TARGET Neptunia_bundle POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${pkg}/LICENSES"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" "${pkg}/LICENSE"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/NOTICE" "${pkg}/NOTICE"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/GPL-3.0-only.txt" "${pkg}/LICENSES/GPL-3.0-only.txt"
        VERBATIM)
    install(FILES "${pkg}/$<TARGET_FILE_NAME:Neptunia>" "${pkg}/manifest.json"
                  "${pkg}/LICENSE" "${pkg}/NOTICE" DESTINATION Neptunia.ayplug)
    install(FILES "${pkg}/LICENSES/GPL-3.0-only.txt" DESTINATION Neptunia.ayplug/LICENSES)
    install(FILES "${pkg}.sha256" DESTINATION .)
endif()

if(NEPTUNIA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
