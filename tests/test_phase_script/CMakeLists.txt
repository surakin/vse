# scripts/test-phase.sh: its choice of phases, and that its "X of Y" is what ctest selects (Phase 6). Every case runs the
# script with --dry-run against this build, reading the changed paths and the current phase from fixture files instead
# of git and CURRENT_PHASE (see check.cmake).
# On Windows the script runs under Git for Windows' bash, found next to git itself (a plain shell has no bash on PATH, and System32's
# bash.exe would be WSL's).
if(CMAKE_HOST_WIN32)
  find_package(Git QUIET)
  if(GIT_EXECUTABLE)
    # git.exe is in cmd/ (a plain shell's PATH), bin/ or mingw64/bin/ (Git Bash's PATH); bash.exe is in the Git folder's bin/ and usr/bin/.
    get_filename_component(_git_dir "${GIT_EXECUTABLE}" DIRECTORY)
    find_program(BASH_PROGRAM bash HINTS "${_git_dir}" "${_git_dir}/../bin" "${_git_dir}/../../bin" "${_git_dir}/../usr/bin"
      "${_git_dir}/../../usr/bin" NO_DEFAULT_PATH)
  endif()
else()
  find_program(BASH_PROGRAM bash)
endif()
# bash is a required prerequisite (BUILD.md): without it these tests would vanish from the build unnoticed (found by the Day 150 review).
if(NOT BASH_PROGRAM)
  message(FATAL_ERROR "tests/test_phase_script: no bash found (Windows: Git for Windows' bash, next to git.exe); BUILD.md lists it as required")
endif()
set(TEST_PHASE_SCRIPT ${CMAKE_SOURCE_DIR}/scripts/test-phase.sh)
set(FIX ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)

# phase_script_case(<name> PHASES <expected> [DISPLAY yes|no] [SIDE <side phases file>] ARGS <script arguments...> [CTEST <ctest -N arguments...>])
function(phase_script_case name)
  cmake_parse_arguments(C "" "PHASES;DISPLAY;SIDE" "ARGS;CTEST" ${ARGN})
  set(display "")
  if(C_DISPLAY)
    set(display "-DEXPECT_DISPLAY=${C_DISPLAY}")
  endif()
  if(C_SIDE)
    list(APPEND display "-DSIDE_FILE=${C_SIDE}")
  endif()
  add_test(NAME test_phase_script_${name}
    COMMAND ${CMAKE_COMMAND} -DBASH=${BASH_PROGRAM} -DSCRIPT=${TEST_PHASE_SCRIPT} -DBUILD=${CMAKE_BINARY_DIR} "-DARGS=${C_ARGS}"
      "-DEXPECT_PHASES=${C_PHASES}" "-DCTEST_ARGS=${C_CTEST}" ${display} -P ${CMAKE_CURRENT_SOURCE_DIR}/check.cmake)
  list(APPEND PHASE_SCRIPT_TESTS test_phase_script_${name})
  set(PHASE_SCRIPT_TESTS ${PHASE_SCRIPT_TESTS} PARENT_SCOPE)
endfunction()

# phase_script_refuses(<name> <message regex> <script arguments...>)
function(phase_script_refuses name text)
  add_test(NAME test_phase_script_${name}
    COMMAND ${CMAKE_COMMAND} -DBASH=${BASH_PROGRAM} -DSCRIPT=${TEST_PHASE_SCRIPT} -DBUILD=${CMAKE_BINARY_DIR} "-DARGS=${ARGN}"
      "-DEXPECT_FAIL_TEXT=${text}" -P ${CMAKE_CURRENT_SOURCE_DIR}/check.cmake)
  list(APPEND PHASE_SCRIPT_TESTS test_phase_script_${name})
  set(PHASE_SCRIPT_TESTS ${PHASE_SCRIPT_TESTS} PARENT_SCOPE)
endfunction()

# Every scoped run leaves out the tests labelled `crash` (the Phase 7 suite crashes processes on purpose) and `soak` (the long benches);
# --all keeps both, --crashes and --soak keep one each.
set(PLAIN -LE "^(asan|tsan|crash|soak)$")
set(PLAIN_NO_DISPLAY -LE "^(asan|tsan|display|crash|soak)$")

# One explicit phase: all of its tests, in the plain flavor by default.
phase_script_case(explicit_plain PHASES 5 DISPLAY included ARGS 5 --flavor plain CTEST -L "^(phase5)$" ${PLAIN})
# The sanitizer cases use phases that have those flavors on the platform (Windows: plain and asan only, in phases 0, 10 and 13 so far).
if(ENGINE_PLATFORM STREQUAL "windows")
  phase_script_case(explicit_asan PHASES 13 ARGS 13 --flavor asan CTEST -L "^(phase13)$" -L "^asan$" -LE "^(crash|soak)$")
  phase_script_refuses(explicit_tsan "MSVC has no ThreadSanitizer" 2 --flavor tsan)
  phase_script_case(explicit_all_flavors PHASES 13 ARGS 13 --flavor all CTEST -L "^(phase13)$" -LE "^(crash|soak)$")
elseif(ENGINE_PLATFORM STREQUAL "macos")
  # macOS builds one layer more each day (Phase 21): the phases with sanitizer tests there so far are 0, 10, 16 and 21.
  phase_script_case(explicit_asan PHASES 16 ARGS 16 --flavor asan CTEST -L "^(phase16)$" -L "^asan$" -LE "^(crash|soak)$")
  phase_script_case(explicit_tsan PHASES 10 ARGS 10 --flavor tsan CTEST -L "^(phase10)$" -L "^tsan$" -LE "^(crash|soak)$")
  phase_script_case(explicit_all_flavors PHASES 21 ARGS 21 --flavor all CTEST -L "^(phase21)$" -LE "^(crash|soak)$")
else()
  phase_script_case(explicit_asan PHASES 4 ARGS 4 --flavor asan CTEST -L "^(phase4)$" -L "^asan$" -LE "^(crash|soak)$")
  phase_script_case(explicit_tsan PHASES 2 ARGS 2 --flavor tsan CTEST -L "^(phase2)$" -L "^tsan$" -LE "^(crash|soak)$")
  phase_script_case(explicit_all_flavors PHASES 3 ARGS 3 --flavor all CTEST -L "^(phase3)$" -LE "^(crash|soak)$")
endif()
phase_script_case(everything PHASES all ARGS --all --flavor all)
phase_script_case(everything_without_windows PHASES all DISPLAY excluded ARGS --all --no-display CTEST -LE "^(asan|tsan|display)$")
phase_script_case(current_with_crashes PHASES 5 DISPLAY excluded ARGS --current --crashes --current-phase-file ${FIX}/phase5.txt
  CTEST -L "^(phase5)$" -LE "^(asan|tsan|display|soak)$")
# The soak tests (phases 25, 26 and 27 have one each in a Release build): left out of a phase's run, kept with --soak (Day 3 of
# "shorter test runs"). The counts differ only where the build has them; the cases hold either way.
phase_script_case(phase_without_soak PHASES 27 ARGS 27 --flavor plain CTEST -L "^(phase27)$" ${PLAIN})
phase_script_case(phase_with_soak PHASES 27 ARGS 27 --flavor plain --soak CTEST -L "^(phase27)$" -LE "^(asan|tsan|crash)$")
# Without --diff-from-file the script asks git; any result is fine, it only has to work.
phase_script_case(affected_from_git PHASES ANY ARGS --affected --current-phase-file ${FIX}/phase5.txt)
# The current phase: window tests are left out, unless the phase is 1.
phase_script_case(current PHASES 5 DISPLAY excluded ARGS --current --current-phase-file ${FIX}/phase5.txt
  CTEST -L "^(phase5)$" ${PLAIN_NO_DISPLAY})
phase_script_case(current_platform PHASES 1 DISPLAY included ARGS --current --current-phase-file ${FIX}/phase1.txt
  CTEST -L "^(phase1)$" ${PLAIN})
phase_script_case(current_forced_display PHASES 5 DISPLAY included ARGS --current --display --current-phase-file ${FIX}/phase5.txt
  CTEST -L "^(phase5)$" ${PLAIN})
# --affected: the current phase plus the phases of the touched modules.
phase_script_case(affected_rhi PHASES "3 4 5" DISPLAY excluded ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_rhi.txt CTEST -L "^(phase3|phase4|phase5)$" ${PLAIN_NO_DISPLAY})
phase_script_case(affected_jobs PHASES "2 3 4 5 17 18 19 20 29" ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_jobs.txt CTEST -L "^(phase2|phase3|phase4|phase5|phase17|phase18|phase19|phase20|phase29)$" ${PLAIN_NO_DISPLAY})
phase_script_case(affected_runner PHASES "5 6" ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_runner.txt CTEST -L "^(phase5|phase6)$" ${PLAIN_NO_DISPLAY})
phase_script_case(affected_docgen_and_shaders PHASES "3 4 5" ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_docgen_shaders.txt CTEST -L "^(phase3|phase4|phase5)$" ${PLAIN_NO_DISPLAY})
phase_script_case(affected_notes_only PHASES 5 ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_notes.txt CTEST -L "^(phase5)$" ${PLAIN_NO_DISPLAY})
phase_script_case(affected_foundation_source PHASES "0 1 2 3 4 5 7 9 10 11 29" DISPLAY included ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_foundation_source.txt CTEST -L "^(phase0|phase1|phase2|phase3|phase4|phase5|phase7|phase9|phase10|phase11|phase29)$" ${PLAIN})
# Escalations to the whole suite.
phase_script_case(affected_foundation_header PHASES all DISPLAY included ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_foundation_header.txt CTEST ${PLAIN})
# A changed path that is in no line of tests/module_map.txt is an error that stops before the build (it used to widen the run to the
# whole suite, which hid the missing line until a long run had started).
phase_script_refuses(affected_unknown_directory "mystery/new_thing.cpp" --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_unknown.txt)
phase_script_refuses(affected_unknown_directory_runs_nothing "nothing was built or run" --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_unknown.txt)
phase_script_case(affected_cmake_file PHASES all ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_module_cmake.txt CTEST ${PLAIN})
phase_script_case(affected_phase_map PHASES all ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_map.txt CTEST ${PLAIN})
# A build or map file whose change only adds lines does not widen the run (a new module or test must not cost a full run); the same file
# without the additive mark does (affected_cmake_file, affected_phase_map above). tools/docgen/CMakeLists.txt is never a reason.
phase_script_case(affected_additive_phase_map PHASES "5 6" ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_map.txt --additive-from-file ${FIX}/additive_map.txt CTEST -L "^(phase5|phase6)$" ${PLAIN_NO_DISPLAY})
phase_script_case(affected_additive_cmake_file PHASES "4 5" ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_cmake.txt --additive-from-file ${FIX}/additive_cmake.txt CTEST -L "^(phase4|phase5)$" ${PLAIN_NO_DISPLAY})
phase_script_case(affected_additive_root_cmake PHASES "5 6" ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_root_cmake.txt --additive-from-file ${FIX}/diff_root_cmake.txt CTEST -L "^(phase5|phase6)$" ${PLAIN_NO_DISPLAY})
phase_script_case(affected_root_cmake_not_additive PHASES all ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_root_cmake.txt CTEST ${PLAIN})
phase_script_case(affected_docgen_cmake PHASES "3 4 5" ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_docgen_cmake.txt CTEST -L "^(phase3|phase4|phase5)$" ${PLAIN_NO_DISPLAY})
# A test directory's own CMakeLists.txt, even with lines edited or removed, selects the directory's phases and not the suite.
phase_script_case(affected_tests_directory_cmake PHASES "5 20" ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_tests_dir_cmake.txt CTEST -L "^(phase5|phase20)$" ${PLAIN_NO_DISPLAY})
# Side phases (Phase 21 Day 286): --affected adds a side phase this build has tests of, marked "(side)"; one it has none of is not added; one
# already selected is not marked; --current does not add them. Phase 6 stands in for the side phase: every platform builds its tests.
phase_script_case(affected_side_phase PHASES "5 6 (side)" SIDE ${FIX}/side_6.txt ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_notes.txt CTEST -L "^(phase5|phase6)$" ${PLAIN_NO_DISPLAY})
# A side phase with no tests in the run's flavor is not added (phase 6 has plain tests only; Day 286 review). The flavor is asan, which every
# platform runs (Windows refuses tsan).
phase_script_case(affected_side_phase_wrong_flavor PHASES 5 SIDE ${FIX}/side_6.txt ARGS --affected --flavor asan --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_notes.txt CTEST -L "^(phase5)$" -L "^asan$" -LE "^(display|crash|soak)$")
phase_script_case(affected_side_phase_not_built PHASES 5 SIDE ${FIX}/side_99.txt ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_notes.txt CTEST -L "^(phase5)$" ${PLAIN_NO_DISPLAY})
phase_script_case(affected_side_phase_already_selected PHASES "5 6" SIDE ${FIX}/side_6.txt ARGS --affected --current-phase-file ${FIX}/phase5.txt
  --diff-from-file ${FIX}/diff_runner.txt CTEST -L "^(phase5|phase6)$" ${PLAIN_NO_DISPLAY})
phase_script_case(current_ignores_side_phases PHASES 5 DISPLAY excluded SIDE ${FIX}/side_6.txt ARGS --current --current-phase-file ${FIX}/phase5.txt
  CTEST -L "^(phase5)$" ${PLAIN_NO_DISPLAY})
add_test(NAME test_phase_script_bad_side_phases
  COMMAND ${CMAKE_COMMAND} -DBASH=${BASH_PROGRAM} -DSCRIPT=${TEST_PHASE_SCRIPT} -DBUILD=${CMAKE_BINARY_DIR} -DSIDE_FILE=${FIX}/bad.txt
    "-DARGS=--affected;--current-phase-file;${FIX}/phase5.txt;--diff-from-file;${FIX}/diff_notes.txt" "-DEXPECT_FAIL_TEXT=not a phase number"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/check.cmake)
list(APPEND PHASE_SCRIPT_TESTS test_phase_script_bad_side_phases)
# Refusals.
phase_script_refuses(bad_current_phase "not a phase number" --current --current-phase-file ${FIX}/bad.txt)
phase_script_refuses(missing_current_phase "is missing" --current --current-phase-file ${FIX}/nonexistent.txt)
phase_script_refuses(unknown_phase "not a known phase" 99)
phase_script_refuses(bad_flavor "--flavor must be" 5 --flavor sanitized)
phase_script_refuses(unknown_option "unknown option" --everything)

# Every path in the module map exists, so a renamed directory cannot leave a stale line behind.
add_test(NAME test_phase_script_module_map_paths
  COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_SOURCE_DIR} -DMAP=${CMAKE_SOURCE_DIR}/tests/module_map.txt
    -P ${CMAKE_CURRENT_SOURCE_DIR}/module_map_paths.cmake)
list(APPEND PHASE_SCRIPT_TESTS test_phase_script_module_map_paths)
# The flavors of a phase add up to all of its tests: the label expressions neither overlap nor leave one out. On Windows the flavors
# are plain and asan, over the phases that have asan tests there.
if(ENGINE_PLATFORM STREQUAL "windows")
  set(_partition_phases 0 10 13)
  set(_partition_flavors plain,asan)
elseif(ENGINE_PLATFORM STREQUAL "macos")
  set(_partition_phases 0 16 21)
  set(_partition_flavors plain,asan,tsan)
else()
  set(_partition_phases 2 4 5)
  set(_partition_flavors plain,asan,tsan)
endif()
foreach(phase IN LISTS _partition_phases)
  add_test(NAME test_phase_script_flavors_partition_${phase}
    COMMAND ${CMAKE_COMMAND} -DBASH=${BASH_PROGRAM} -DSCRIPT=${TEST_PHASE_SCRIPT} -DBUILD=${CMAKE_BINARY_DIR} -DPHASE=${phase}
      -DFLAVORS=${_partition_flavors} -P ${CMAKE_CURRENT_SOURCE_DIR}/partition.cmake)
  list(APPEND PHASE_SCRIPT_TESTS test_phase_script_flavors_partition_${phase})
endforeach()

# Every test's programs are built by its flavor's build target, which is all scripts/test-phase.sh builds (maintenance "shorter
# test runs", Day 1). The planted listing has a plain check of a tsan binary and a program no target makes; both are named.
add_test(NAME test_phase_script_flavor_targets
  COMMAND ${CMAKE_COMMAND} -DBUILD=${CMAKE_BINARY_DIR} -DCTEST=${CMAKE_CTEST_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/flavor_targets.cmake)
add_test(NAME test_phase_script_flavor_targets_planted
  COMMAND ${CMAKE_COMMAND} -DLISTING=${FIX}/flavor_listing.txt -DTARGETS=${FIX}/flavor_targets.txt -DBUILD=/build
    -P ${CMAKE_CURRENT_SOURCE_DIR}/flavor_targets.cmake)
set_tests_properties(test_phase_script_flavor_targets_planted PROPERTIES PASS_REGULAR_EXPRESSION
  "a check of a tsan binary labelled plain \\(plain\\) runs a_tests_tsan, which engine_tests_plain does not build.*a program no target makes: its program /build/tests/a/forgotten is no target's file")
list(APPEND PHASE_SCRIPT_TESTS test_phase_script_flavor_targets test_phase_script_flavor_targets_planted)

# The build step builds only the chosen flavors' targets, with --jobs build jobs unless CMAKE_BUILD_PARALLEL_LEVEL is set (the dry run
# prints the plan; Day 1 of "shorter test runs").
if(ENGINE_PLATFORM STREQUAL "windows")
  set(_all_flavor_targets "engine_tests_plain engine_tests_asan")
else()
  set(_all_flavor_targets "engine_tests_plain engine_tests_asan engine_tests_tsan")
endif()
foreach(case "plain|--flavor;plain;--jobs;7|--parallel 7 --target engine_tests_plain\n"
             "asan|--flavor;asan;--jobs;3|--parallel 3 --target engine_tests_asan\n"
             "all|--flavor;all;--jobs;5|--parallel 5 --target ${_all_flavor_targets}\n")
  string(REPLACE "|" ";" parts "${case}")
  list(GET parts 0 name)
  list(SUBLIST parts 1 4 args)
  list(GET parts 5 expect)
  add_test(NAME test_phase_script_build_plan_${name}
    COMMAND ${BASH_PROGRAM} ${TEST_PHASE_SCRIPT} --dry-run --build-dir ${CMAKE_BINARY_DIR} 0 ${args})  # phase 0 has every flavor
  # A tree that never built the flavor (a plain-only tree, such as CI's) has no tests of it: the script says so and the test skips.
  set_tests_properties(test_phase_script_build_plan_${name} PROPERTIES PASS_REGULAR_EXPRESSION "would build: [^\n]* ${expect}"
    SKIP_REGULAR_EXPRESSION "contains no tests; nothing ran")
  list(APPEND PHASE_SCRIPT_TESTS test_phase_script_build_plan_${name})
endforeach()
# The long-test warning after a run (Day 3): over 30 s plain or 60 s sanitized, without the soak label. The fixture's soak test
# (script_stress_large) is left out only where this build has it: an optimized build, the condition in game/script_bench.
if(CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
  set(_soak_line "")
else()
  set(_soak_line "\n *300.0 s  script_stress_large")
endif()
add_test(NAME test_phase_script_long_warning
  COMMAND ${BASH_PROGRAM} ${TEST_PHASE_SCRIPT} --build-dir ${CMAKE_BINARY_DIR} --report-long ${FIX}/long_tests.xml)
# Every line after the header is checked in order, so a test left in or out shows.
set_tests_properties(test_phase_script_long_warning PROPERTIES PASS_REGULAR_EXPRESSION
  "WARNING: these tests ran over 30 s [^\n]*:${_soak_line}\n *75.5 s  a sanitized test of 75 seconds \\[tsan\\]\n *45.2 s  a plain test of 45 seconds\n *31.0 s  quotes \"and\" & in a long name\n$")
list(APPEND PHASE_SCRIPT_TESTS test_phase_script_long_warning)
# The same under the one-true-awk (macOS's family; on Linux `nawk`), which refuses a newline in an awk -v value: the warning must not
# end the run there (Day 3 review). The script finds `awk` on PATH, so the check puts a directory with that awk first.
find_program(ENGINE_BWK_AWK NAMES nawk original-awk)
if(ENGINE_BWK_AWK AND NOT CMAKE_HOST_WIN32)
  set(_awk_dir ${CMAKE_CURRENT_BINARY_DIR}/bwk_awk)
  file(MAKE_DIRECTORY ${_awk_dir})
  file(CREATE_LINK ${ENGINE_BWK_AWK} ${_awk_dir}/awk SYMBOLIC)
  add_test(NAME test_phase_script_long_warning_bwk_awk
    COMMAND ${CMAKE_COMMAND} -E env "PATH=${_awk_dir}:$ENV{PATH}" ${BASH_PROGRAM} ${TEST_PHASE_SCRIPT} --build-dir ${CMAKE_BINARY_DIR}
      --report-long ${FIX}/long_tests.xml)
  set_tests_properties(test_phase_script_long_warning_bwk_awk PROPERTIES PASS_REGULAR_EXPRESSION "75.5 s  a sanitized test of 75 seconds")
  list(APPEND PHASE_SCRIPT_TESTS test_phase_script_long_warning_bwk_awk)
endif()
add_test(NAME test_phase_script_long_quiet
  COMMAND ${BASH_PROGRAM} ${TEST_PHASE_SCRIPT} --build-dir ${CMAKE_BINARY_DIR} --report-long ${FIX}/diff_jobs.txt)
set_tests_properties(test_phase_script_long_quiet PROPERTIES FAIL_REGULAR_EXPRESSION "WARNING")
list(APPEND PHASE_SCRIPT_TESTS test_phase_script_long_quiet)

# The base --affected compares with: --since, the day start --start-day records, the upstream merge-base, the phase's start (Day 2).
find_package(Git QUIET)
if(GIT_EXECUTABLE)
  add_test(NAME test_phase_script_base
    COMMAND ${CMAKE_COMMAND} -DBASH=${BASH_PROGRAM} -DSCRIPT=${TEST_PHASE_SCRIPT} -DBUILD=${CMAKE_BINARY_DIR} -DGIT=${GIT_EXECUTABLE}
      -DWORK=${CMAKE_CURRENT_BINARY_DIR}/base_repo -P ${CMAKE_CURRENT_SOURCE_DIR}/base.cmake)
  list(APPEND PHASE_SCRIPT_TESTS test_phase_script_base)
endif()
add_test(NAME test_phase_script_build_plan_env
  COMMAND ${CMAKE_COMMAND} -E env CMAKE_BUILD_PARALLEL_LEVEL=2 ${BASH_PROGRAM} ${TEST_PHASE_SCRIPT} --dry-run --build-dir ${CMAKE_BINARY_DIR} 0)
set_tests_properties(test_phase_script_build_plan_env PROPERTIES PASS_REGULAR_EXPRESSION "would build: cmake --build [^ ]+ --target engine_tests_plain\n")
list(APPEND PHASE_SCRIPT_TESTS test_phase_script_build_plan_env)

engine_label_tests(${PHASE_SCRIPT_TESTS})
