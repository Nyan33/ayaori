# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.20)
project(AyaoriExamples LANGUAGES C CXX)
if(NOT TARGET Ayaori::SDK)
  find_package(AyaoriSDK 2 REQUIRED CONFIG)
endif()
ayaori_add_plugin(Reed ID org.ayaori.reed VENDOR Ayaori VERSION 1.0.0
  ROLE instrument MIDI SOURCES Reed.c)
ayaori_add_plugin(Trim ID org.ayaori.trim VENDOR Ayaori VERSION 1.0.0
  ROLE effect SOURCES Trim.cpp)
