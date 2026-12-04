# Runs a demo or a probe and checks its exit code and output (the runner behind the demo and GPU tests). A C++ program since Phase 29
# Day 530 (it was game/rhi_demo/expect_run.cmake, run with cmake -P). The matcher is the one ctest uses (vendored kwsys regex).
add_executable(expect_run main.cpp ${CMAKE_SOURCE_DIR}/tools/vsebuild/test/regex.cpp)
target_compile_options(expect_run PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_include_directories(expect_run PRIVATE ${CMAKE_SOURCE_DIR}/tools/vsebuild)
target_link_libraries(expect_run PRIVATE gate_support kwsys_regex)
