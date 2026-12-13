# SPDX-License-Identifier: GPL-3.0-only
# Only run against local test outputs whose provenance the caller controls.
cmake_minimum_required(VERSION 3.20)
file(REAL_PATH "${package}" path)
file(READ "${path}.sha256" pin)
string(STRIP "${pin}" pin)
string(RANDOM LENGTH 12 ALPHABET abcdef0123456789 nonce)
set(tmp "${CMAKE_CURRENT_BINARY_DIR}/proof/${name}-${nonce}")
file(MAKE_DIRECTORY "${tmp}")
function(run program)
  execute_process(COMMAND "${program}" "${path}" "${pin}" ${ARGN} COMMAND_ERROR_IS_FATAL ANY)
endfunction()
run("${probe}")
run("${song}" "${CMAKE_CURRENT_LIST_DIR}/../../v1.ayaori" 3 1 2 "${tmp}/session.wav")
execute_process(COMMAND "${song}" "${path}" "${pin}"
    "${CMAKE_CURRENT_LIST_DIR}/../../src/devices/tests/studio-v3.ayaori" 3 1 2 "${tmp}/unsupported.wav"
    RESULT_VARIABLE unsupported ERROR_VARIABLE diagnostic)
if(unsupported EQUAL 0 OR EXISTS "${tmp}/unsupported.wav" OR NOT diagnostic MATCHES "v1/v2")
  message(FATAL_ERROR "ay-song must reject Studio files instead of dropping unsupported edits: ${diagnostic}")
endif()
run("${demo}" "${tmp}/cartridge")
run("${midi}" "${tmp}/cartridge.mid" "${tmp}/cartridge.aypreset" "${tmp}/cartridge.wav")
file(SIZE "${tmp}/session.wav" session_bytes)
file(SIZE "${tmp}/cartridge.wav" cue_bytes)
if(NOT session_bytes EQUAL 3072044 OR NOT cue_bytes EQUAL 2553644)
  message(FATAL_ERROR "Unexpected rendered lengths: ${session_bytes}, ${cue_bytes}")
endif()
foreach(item session cartridge)
  file(SHA256 "${tmp}/${item}.wav" hash)
  message(STATUS "${name} ${item}.wav SHA-256 ${hash}")
endforeach()
# Only this invocation's generated outputs; never touch a supplied input.
file(REMOVE "${tmp}/session.wav" "${tmp}/cartridge.mid"
            "${tmp}/cartridge.aypreset" "${tmp}/cartridge.wav")
