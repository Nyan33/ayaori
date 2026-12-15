# SPDX-License-Identifier: GPL-3.0-only
include("${CMAKE_CURRENT_LIST_DIR}/first_run_art.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/studio_updates.cmake")
target_sources(AyaoriStudio PRIVATE first_run_state.cpp first_run_controls.cpp
    first_run_wizard.cpp first_run_smoke.cpp)
add_test(NAME desktop_first_run COMMAND AyaoriStudio --smoke-first-run
    "${CMAKE_CURRENT_BINARY_DIR}/proof-first-run")
set_tests_properties(desktop_first_run PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
