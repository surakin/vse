# The checks of the C API and the shared library (the ABI snapshot, the shared option, the coverage of the C table by engine.h, the
# tutorial page against its program, the iOS compile of the header). A C++ program since Phase 29 Day 529 (they were CMake scripts
# under tests/engine_library).
add_executable(engine_library_check main.cpp)
target_compile_options(engine_library_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(engine_library_check PRIVATE gate_support)
