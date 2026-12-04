# The runners of the macOS tests that read a program's output: the autorelease pools of the reset loop and of the Cocoa host, and the
# planted Metal validation error. A C++ program since Phase 29 Day 530 (they were three CMake scripts under tests/*/macos); it builds on
# every platform, so its logic is tested with stand-in programs beside the Mac's real runs.
add_executable(macos_checks main.cpp)
target_compile_options(macos_checks PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(macos_checks PRIVATE gate_support)
