# SPDX-License-Identifier: GPL-3.0-only
# A private, generated package in the test tree. Not part of install or deployment.
file(MAKE_DIRECTORY "${ROOT}/Probe.ayplug")
file(COPY "${MODULE}" DESTINATION "${ROOT}/Probe.ayplug")
get_filename_component(module "${MODULE}" NAME)
file(SHA256 "${MODULE}" pin)
file(WRITE "${ROOT}/Probe.ayplug/manifest.json"
  "{\"format\":\"ayplug\",\"abi\":2,\"id\":\"org.ayaori.probe\",\"name\":\"Probe\",\"vendor\":\"Ayaori\",\"version\":\"1.0.0\",\"role\":\"instrument\",\"target\":\"${TARGET}\",\"module\":\"${module}\",\"sha256\":\"${pin}\",\"inputs\":0,\"outputs\":2,\"midi\":true}")
if(DROP)
    execute_process(COMMAND "${STUDIO}" --smoke-drop "${ROOT}" "${ROOT}/Probe.ayplug" org.ayaori.probe "${pin}" COMMAND_ERROR_IS_FATAL ANY)
    return()
endif()
execute_process(COMMAND "${LIVE}" "${ROOT}/Probe.ayplug" org.ayaori.probe "${pin}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CORE}" "${ROOT}/Probe.ayplug" org.ayaori.probe "${pin}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${STUDIO}" --smoke-ayplug "${ROOT}" "${ROOT}/Probe.ayplug" org.ayaori.probe "${pin}" COMMAND_ERROR_IS_FATAL ANY)
