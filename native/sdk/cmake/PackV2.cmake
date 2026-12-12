# SPDX-License-Identifier: GPL-3.0-only
get_filename_component(leaf "${module}" NAME)
get_filename_component(package "${dir}" NAME)
get_filename_component(stem "${leaf}" NAME_WE)
if(NOT "${stem}.ayplug" STREQUAL "${package}")
  message(FATAL_ERROR "Do not override the module basename")
endif()
if(IS_SYMLINK "${dir}" OR IS_SYMLINK "${dir}/${leaf}" OR
   IS_SYMLINK "${dir}/manifest.json" OR IS_SYMLINK "${dir}.sha256")
  message(FATAL_ERROR "Use a clean local output directory")
endif()
file(MAKE_DIRECTORY "${dir}")
configure_file("${module}" "${dir}/${leaf}" COPYONLY)
file(SHA256 "${dir}/${leaf}" hash)
file(WRITE "${dir}/manifest.json"
  "{\"format\":\"ayplug\",\"abi\":2,\"id\":\"${id}\",\"name\":\"${name}\",\"vendor\":\"${vendor}\",\"version\":\"${version}\",\"role\":\"${role}\",\"target\":\"${platform}\",\"module\":\"${leaf}\",\"sha256\":\"${hash}\",\"inputs\":${inputs},\"outputs\":2,\"midi\":${midi}}\n")
file(WRITE "${dir}.sha256" "${hash}\n")
