# The cross-target syntax checks of the neutral headers (debug, file layer, RHI, settings, type vocabulary): clang's -fsyntax-only for
# Windows and macOS with the standard-header stand-ins of tests/debug/cross_syntax/shim. A C++ program since Phase 29 Day 530 (they were
# five CMake scripts under tests/*/cross_syntax).
add_executable(cross_syntax_check main.cpp)
target_compile_options(cross_syntax_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(cross_syntax_check PRIVATE gate_support)
