# SPDX-License-Identifier: GPL-3.0-only
# Relocatable and usable from a C-only project; no Qt, DAW or package registry.
include_guard(GLOBAL)
get_filename_component(_ayaori_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(_ayaori_include "${_ayaori_prefix}/include/ayaori")
if(NOT EXISTS "${_ayaori_include}/ayplug_v2.h")
  set(AyaoriSDK_FOUND FALSE)
  set(AyaoriSDK_NOT_FOUND_MESSAGE "Missing Ayaori ABI 2 headers")
  return()
endif()
add_library(Ayaori::SDK INTERFACE IMPORTED GLOBAL)
set_property(TARGET Ayaori::SDK PROPERTY INTERFACE_INCLUDE_DIRECTORIES "${_ayaori_include}")
include("${CMAKE_CURRENT_LIST_DIR}/Plugin.cmake")
