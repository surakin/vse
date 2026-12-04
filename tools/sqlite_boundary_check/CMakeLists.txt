# SQLite boundary gate: see main.cpp. Registered as ctest cases (label: database). A C++ program since Phase 29 Day 528 (it was check.cmake; the two gave the same report on the tree and on every fixture).
add_executable(sqlite_boundary_check main.cpp)
target_compile_options(sqlite_boundary_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(sqlite_boundary_check PRIVATE gate_support)
set(BOUNDARY_FIXTURES ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)

function(boundary_test name root allowlist)
  add_test(NAME ${name} COMMAND sqlite_boundary_check --root ${root} --allowlist ${allowlist})
  set_tests_properties(${name} PROPERTIES LABELS database)
endfunction()

# The real tree must be clean, with its own allow list.
add_test(NAME sqlite_boundary_check COMMAND sqlite_boundary_check --root ${CMAKE_SOURCE_DIR})
set_tests_properties(sqlite_boundary_check PROPERTIES LABELS database)

# Planted violations (an include, a function, a type, a macro, a link, in engine/, tests/) must be reported, each by line.
boundary_test(sqlite_boundary_check_planted ${BOUNDARY_FIXTURES}/bad ${BOUNDARY_FIXTURES}/good/allowlist.txt)
set_tests_properties(sqlite_boundary_check_planted PROPERTIES WILL_FAIL TRUE)
boundary_test(sqlite_boundary_check_planted_count ${BOUNDARY_FIXTURES}/bad ${BOUNDARY_FIXTURES}/good/allowlist.txt)
set_tests_properties(sqlite_boundary_check_planted_count PROPERTIES
  PASS_REGULAR_EXPRESSION "engine/CMakeLists.txt:2:.*engine/CMakeLists.txt:6:.*engine/leak.cpp:1:.*engine/leak.cpp:2:.*engine/leak.cpp:3:.*engine/other/macro.h:1:.*tests/leak_test.cpp:1:.*7 problem")

# A clean tree passes: the home directory may name SQLite; comments, strings and a similarly named public header are not violations.
boundary_test(sqlite_boundary_check_clean ${BOUNDARY_FIXTURES}/good ${BOUNDARY_FIXTURES}/good/allowlist.txt)
# A stale allow-list entry fails, and so does an entry without a reason.
boundary_test(sqlite_boundary_check_stale ${BOUNDARY_FIXTURES}/good ${BOUNDARY_FIXTURES}/good/stale_allowlist.txt)
set_tests_properties(sqlite_boundary_check_stale PROPERTIES WILL_FAIL TRUE)
boundary_test(sqlite_boundary_check_stale_message ${BOUNDARY_FIXTURES}/good ${BOUNDARY_FIXTURES}/good/stale_allowlist.txt)
set_tests_properties(sqlite_boundary_check_stale_message PROPERTIES PASS_REGULAR_EXPRESSION "stale entry engine/app/")
boundary_test(sqlite_boundary_check_no_reason ${BOUNDARY_FIXTURES}/good ${BOUNDARY_FIXTURES}/good/no_reason_allowlist.txt)
set_tests_properties(sqlite_boundary_check_no_reason PROPERTIES WILL_FAIL TRUE)

engine_label_tests(sqlite_boundary_check sqlite_boundary_check_planted sqlite_boundary_check_planted_count sqlite_boundary_check_clean
                   sqlite_boundary_check_stale sqlite_boundary_check_stale_message sqlite_boundary_check_no_reason)
