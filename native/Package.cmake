# SPDX-License-Identifier: GPL-3.0-only
# The descriptor strings (including unit labels) are UTF-8 by contract.
if(MSVC)
  add_compile_options(/utf-8)
endif()
function(ay_package name)
  if(ANDROID AND ANDROID_ABI STREQUAL "arm64-v8a")
    set(arch android-arm64)
  elseif(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "arm|ARM|aarch")
    set(arch windows-x86_64)
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64")
    set(arch linux-x86_64)
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    set(arch linux-arm64)
  else()
    message(FATAL_ERROR "No AyPlug target for this architecture")
  endif()
  set(base "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  set(dir "${CMAKE_CURRENT_BINARY_DIR}/${name}.ayplug")
  target_include_directories(${name} PRIVATE "${base}/include")
  target_compile_definitions(${name} PRIVATE AY_BUILD_PLUGIN=1)
  set_target_properties(${name} PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden
    C_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
  if(MINGW)
    target_link_options(${name} PRIVATE -static)
  endif()
  add_custom_target(${name}_bundle ALL
    COMMAND "${CMAKE_COMMAND}" "-Dmodule=$<TARGET_FILE:${name}>" "-Ddir=${dir}"
      "-Dname=${name}" "-Darch=${arch}" "-Dsrc=${CMAKE_CURRENT_SOURCE_DIR}"
      -P "${base}/Pack.cmake"
    DEPENDS ${name} VERBATIM)
endfunction()

# Tests only read pins from the corresponding local build directory.
function(ay_check name test)
  set(base "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  add_executable(${test} tests/${test}.cpp ${ARGN})
  target_include_directories(${test} PRIVATE src "${base}/tests" "${base}/include" "${base}/host")
  target_link_libraries(${test} PRIVATE ${CMAKE_DL_LIBS})
  add_dependencies(${test} ${name}_bundle)
  add_test(NAME ${test} COMMAND ${test} "${CMAKE_CURRENT_BINARY_DIR}/${name}.ayplug")
endfunction()
