# The tool test of crash_extract: the tool on committed fixtures (a good envelope, one with no minidump, a truncated one, a missing
# file). A C++ program since Phase 29 Day 528 (it was crash_extract/tool_test.cmake).
add_executable(crash_extract_check main.cpp)
target_compile_options(crash_extract_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(crash_extract_check PRIVATE gate_support)
add_test(NAME crash_extract_tool
  COMMAND crash_extract_check
    --fixtures ${CMAKE_SOURCE_DIR}/tools/crash_extract/fixtures
    --work ${ENGINE_TEST_TMP_DIR}/crash_extract)
set_tests_properties(crash_extract_tool PROPERTIES LABELS debug TIMEOUT 120)
engine_label_tests(crash_extract_tool)
