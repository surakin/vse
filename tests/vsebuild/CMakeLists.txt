# The tests of vsebuild, the engine's build tool (Phase 29): the command layer's unit tests (one Catch2 executable per sanitizer
# flavor, like tests/cstr: Catch2 needs exceptions, so ENGINE_PRODUCTION_COMPILE_OPTIONS is not applied), and two checks of the
# bootstrap that run bash scripts (Linux and macOS; on Windows bootstrap.ps1 is checked on the PC).
find_package(Threads REQUIRED)
include(Catch)

# The child os::Process tests start (process_test.cpp); plain only, it is a program the tests run, not a test.
add_executable(process_child process_child.cpp)
target_link_libraries(process_child PRIVATE foundation_io)
# The compiler the executor tests run (executor_test.cpp); plain only, like process_child.
add_executable(fake_compiler fake_compiler.cpp)
target_link_libraries(fake_compiler PRIVATE foundation_io)

function(engine_add_vsebuild_tests target lib graph_lib suffix label)
  add_executable(${target} cli_test.cpp graph_test.cpp scan_test.cpp process_test.cpp deps_test.cpp toolchain_test.cpp probe_test.cpp executor_test.cpp rules_test.cpp compare_test.cpp test_runner_test.cpp selection_test.cpp git_state_test.cpp fake_host.cpp)
  add_dependencies(${target} process_child fake_compiler)
  target_link_libraries(${target} PRIVATE ${lib} ${graph_lib} Catch2::Catch2WithMain Threads::Threads)
  target_compile_definitions(${target} PRIVATE VSEBUILD_DEPS_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/tools/module_deps_check/fixtures"
                                               VSEBUILD_REPO_DIR="${CMAKE_SOURCE_DIR}"
                                               GIT_STATE_TMP_DIR="${CMAKE_BINARY_DIR}/test-tmp/vsebuild/git_state"
                                               TEST_PHASE_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/tests/test_phase_script/fixtures"
                                               VSEBUILD_SCAN_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/tests/vsebuild/fixtures/scan"
                                               VSEBUILD_TOOLCHAIN_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/tests/vsebuild/fixtures/toolchain"
                                               PROCESS_CHILD_PATH="$<TARGET_FILE:process_child>"
                                               PROCESS_TEST_TMP_DIR="${ENGINE_TEST_TMP_DIR}/vsebuild/process_${label}"
                                               FAKE_COMPILER_PATH="$<TARGET_FILE:fake_compiler>"
                                               EXECUTOR_TEST_TMP_DIR="${ENGINE_TEST_TMP_DIR}/vsebuild/executor_${label}")
  if(label STREQUAL "asan")
    engine_asan_runtime(${target})
  endif()
  engine_discover_tests(${target} TEST_SUFFIX "${suffix}" PROPERTIES LABELS "${label}")
endfunction()

engine_add_vsebuild_tests(vsebuild_tests vsebuild_lib vsebuild_graph "" "vsebuild")
if(ENGINE_HAVE_ASAN)
  engine_add_vsebuild_tests(vsebuild_tests_asan vsebuild_lib_asan vsebuild_graph_asan " [asan]" "asan")
endif()
if(ENGINE_HAVE_TSAN)
  engine_add_vsebuild_tests(vsebuild_tests_tsan vsebuild_lib_tsan vsebuild_graph_tsan " [tsan]" "tsan")
endif()

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Windows")
  find_program(VSEBUILD_BASH bash REQUIRED)
  # bootstrap.cpp names exactly the engine sources the tool needs (the list a static linker would pull; bootstrap_sources.sh).
  add_test(NAME bootstrap_sources_check
    COMMAND ${VSEBUILD_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/bootstrap_sources.sh --check --cxx ${CMAKE_CXX_COMPILER}
            --work ${ENGINE_TEST_TMP_DIR}/vsebuild/sources)
  # bootstrap.sh builds the tool in one command and the tool runs.
  add_test(NAME bootstrap_smoke
    COMMAND ${VSEBUILD_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/bootstrap_smoke.sh ${CMAKE_SOURCE_DIR}/bootstrap.sh ${CMAKE_CXX_COMPILER}
            ${ENGINE_TEST_TMP_DIR}/vsebuild/smoke)
  set_tests_properties(bootstrap_sources_check bootstrap_smoke PROPERTIES LABELS vsebuild)
  engine_label_tests(bootstrap_sources_check bootstrap_smoke)
  # The tool builds itself from the scan and its own rules, and plans what the bootstrapped tool plans (the linux
  # configuration; the executor runs on Linux only so far, KNOWN-ISSUES.md).
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME self_host_check
      COMMAND ${VSEBUILD_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/self_host_check.sh ${CMAKE_SOURCE_DIR} ${CMAKE_CXX_COMPILER}
              ${ENGINE_TEST_TMP_DIR}/vsebuild/self_host)
    set_tests_properties(self_host_check PROPERTIES LABELS vsebuild)
    engine_label_tests(self_host_check)
    # The layers vsebuild builds so far, compared command by command with this CMake tree (tools/vsebuild/cmake_differences.txt
    # lists the intended differences); skipped (77) in a tree it does not cover yet.
    add_test(NAME compare_cmake_check
      COMMAND ${VSEBUILD_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/compare_cmake_check.sh ${CMAKE_SOURCE_DIR} ${CMAKE_BINARY_DIR}
              $<TARGET_FILE:vsebuild> ${ENGINE_TEST_TMP_DIR}/vsebuild/compare_cmake)
    set_tests_properties(compare_cmake_check PROPERTIES LABELS vsebuild SKIP_RETURN_CODE 77)
    engine_label_tests(compare_cmake_check)
    # The tests vsebuild lists for the Catch2 executables it builds so far, compared with ctest's: names and labels (skipped, 77,
    # without Python 3).
    add_test(NAME test_runner_check
      COMMAND ${VSEBUILD_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/test_runner_check.sh ${CMAKE_SOURCE_DIR} ${CMAKE_BINARY_DIR}
              $<TARGET_FILE:vsebuild> ${ENGINE_TEST_TMP_DIR}/vsebuild/test_runner)
    set_tests_properties(test_runner_check PROPERTIES LABELS vsebuild SKIP_RETURN_CODE 77)
    engine_label_tests(test_runner_check)
  endif()
endif()
