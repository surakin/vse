# The no-network gate: a built binary links no network or TLS library and imports no network function (the crash handler must
# not be able to upload anything). A C++ program since Phase 29 Day 529 (it was check_no_network.cmake and its macOS and Windows forms).
add_executable(no_network_check main.cpp)
target_compile_options(no_network_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(no_network_check PRIVATE gate_support)
