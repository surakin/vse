# The checks of the demos that are not a run of a demo: the README's settings block against --help, the committed textures against the
# minter, and the command line of the settings options. A C++ program since Phase 29 Day 530 (they were three CMake scripts under game/).
add_executable(demo_checks main.cpp ${CMAKE_SOURCE_DIR}/tools/vsebuild/test/regex.cpp)
target_compile_options(demo_checks PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_include_directories(demo_checks PRIVATE ${CMAKE_SOURCE_DIR}/tools/vsebuild)
target_link_libraries(demo_checks PRIVATE gate_support kwsys_regex)
