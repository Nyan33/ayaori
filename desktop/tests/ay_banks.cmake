# SPDX-License-Identifier: GPL-3.0-only
# Opt-in local fixtures only. Pin the caller's exact binaries at configure
# time; never discover, copy into an installation, or authorize a user's
# plug-ins during normal CTest. The Studio test stages its own temp folder.
if(AYAORI_TEST_IVORY_PACKAGE)
    set(_pkg "${AYAORI_TEST_IVORY_PACKAGE}")
    if(EXISTS "${_pkg}/IvoryEditor${CMAKE_SHARED_MODULE_SUFFIX}")
        file(SHA256 "${_pkg}/IvoryCart${CMAKE_SHARED_MODULE_SUFFIX}" _dsp)
        file(SHA256 "${_pkg}/IvoryEditor${CMAKE_SHARED_MODULE_SUFFIX}" _ui)
        add_test(NAME desktop_ay_ivory COMMAND AyaoriStudio --smoke-ivory
            "${CMAKE_CURRENT_BINARY_DIR}/proof-ivory" "${_pkg}" "${_dsp}" "${_ui}")
        set_tests_properties(desktop_ay_ivory PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 150)
    endif()
endif()

function(ay_bank_test name plugin)
    string(TOUPPER "${name}" key)
    set(AYAORI_TEST_${key}_PACKAGE "" CACHE PATH "Optional locally built ${plugin} ABI2 package fixture")
    set(AYAORI_TEST_${key}_BANK "" CACHE FILEPATH "Synthetic ${plugin} bank with a sounding MIDI 60")
    set(pkg "${AYAORI_TEST_${key}_PACKAGE}")
    set(bank "${AYAORI_TEST_${key}_BANK}")
    if(pkg AND bank)
        file(SHA256 "${pkg}/${plugin}${CMAKE_SHARED_MODULE_SUFFIX}" dsp)
        add_test(NAME desktop_ay_${name} COMMAND AyaoriStudio --smoke-bank
            "${CMAKE_CURRENT_BINARY_DIR}/proof-${name}-bank" "${pkg}" "org.ayaori.${name}" "${dsp}" "${bank}")
        set_tests_properties(desktop_ay_${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 150)
    endif()
endfunction()
ay_bank_test(kinu Kinu)
ay_bank_test(noref NoRef)

# Native UI tests use reference NRB1 fixtures with two or more slices,
# recorded by the NoRef SDK test project. The editor and DSP are separate
# approvals; never auto-load from the system or enable scanning on startup.
set(AYAORI_TEST_NOREF_EDITOR_PACKAGE "" CACHE PATH "Optional NoRef ABI2 package with Qt editor")
if(AYAORI_TEST_NOREF_EDITOR_PACKAGE)
    set(_pkg "${AYAORI_TEST_NOREF_EDITOR_PACKAGE}")
    file(SHA256 "${_pkg}/NoRef${CMAKE_SHARED_MODULE_SUFFIX}" _dsp)
    file(SHA256 "${_pkg}/NoRefWindow${CMAKE_SHARED_MODULE_SUFFIX}" _ui)
    foreach(deck A B)
        set(AYAORI_TEST_NOREF_DECK_${deck} "" CACHE FILEPATH "Synthetic reference deck ${deck}.nrb")
        if(AYAORI_TEST_NOREF_DECK_${deck})
            add_test(NAME desktop_ay_noref_${deck} COMMAND AyaoriStudio --smoke-bank
                "${CMAKE_CURRENT_BINARY_DIR}/proof-noref-${deck}" "${_pkg}" org.ayaori.noref
                "${_dsp}" "${AYAORI_TEST_NOREF_DECK_${deck}}" "${_ui}")
            set_tests_properties(desktop_ay_noref_${deck} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 150)
        endif()
    endforeach()
endif()

set(AYAORI_TEST_KINU_FACTORY_PACKAGE "" CACHE PATH "Kinu ABI2 with the current or legacy AYP3 factory presets and media")
if(AYAORI_TEST_KINU_FACTORY_PACKAGE)
    set(_pkg "${AYAORI_TEST_KINU_FACTORY_PACKAGE}")
    file(SHA256 "${_pkg}/Kinu${CMAKE_SHARED_MODULE_SUFFIX}" _dsp)
    add_test(NAME desktop_ay_kinu_factory COMMAND AyaoriStudio --smoke-bank
        "${CMAKE_CURRENT_BINARY_DIR}/proof-kinu-factory" "${_pkg}" org.ayaori.kinu "${_dsp}" --factory)
    set_tests_properties(desktop_ay_kinu_factory PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 150)
endif()
