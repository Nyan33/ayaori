# The core, Android library and command-line renderer never depend on an updater.
find_package(Qt6 6.5 REQUIRED COMPONENTS Network)
set(ayaori_puff "${PROJECT_SOURCE_DIR}/third_party/puff/puff.c")
# Unmodified upstream puff also compiles as C++; do not enable C globally.
set_source_files_properties("${ayaori_puff}" PROPERTIES LANGUAGE CXX)
add_library(studio_updates STATIC update_catalog.cpp update_archive.cpp
    update_transaction.cpp update_service.cpp "${ayaori_puff}")
target_link_libraries(studio_updates PUBLIC studio_library PRIVATE Qt6::Concurrent)
target_compile_definitions(studio_updates PRIVATE NOMINMAX AYAORI_VERSION="${PROJECT_VERSION}")
target_sources(AyaoriStudio PRIVATE update_transport.cpp)
target_link_libraries(AyaoriStudio PRIVATE studio_updates Qt6::Network)

# The test supplies its own link-time HTTPS transport and never contacts GitHub.
add_executable(studio_update_test update_test.cpp)
target_link_libraries(studio_update_test PRIVATE studio_updates)
add_test(NAME desktop_update_transactions COMMAND studio_update_test)
