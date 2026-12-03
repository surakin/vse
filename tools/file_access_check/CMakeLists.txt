# File access gate: see main.cpp. Registered as ctest cases (label: io). A C++ program since Phase 29 Day 527 (it was check.cmake, run with
# cmake -P; the two gave the same report on the tree and on every fixture before the script was deleted).
add_executable(file_access_check main.cpp)
target_compile_options(file_access_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(file_access_check PRIVATE gate_support)
set(FILE_ACCESS_FIXTURES ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)

function(file_access_test name root allowlist)
  add_test(NAME ${name} COMMAND file_access_check --root ${root} --allowlist ${allowlist})
  set_tests_properties(${name} PROPERTIES LABELS io)
endfunction()

# The real tree must be clean, with its own allow list.
add_test(NAME file_access_check COMMAND file_access_check --root ${CMAKE_SOURCE_DIR})
set_tests_properties(file_access_check PROPERTIES LABELS io)

# Planted violations (stdio, POSIX, directory, stream and filesystem calls, a violation in tools/) must be reported, each by line.
file_access_test(file_access_check_planted ${FILE_ACCESS_FIXTURES}/bad ${FILE_ACCESS_FIXTURES}/good/allowlist.txt)
set_tests_properties(file_access_check_planted PROPERTIES WILL_FAIL TRUE)
file_access_test(file_access_check_planted_count ${FILE_ACCESS_FIXTURES}/bad ${FILE_ACCESS_FIXTURES}/good/allowlist.txt)
set_tests_properties(file_access_check_planted_count PROPERTIES
  PASS_REGULAR_EXPRESSION "engine/leak.cpp:1:.*engine/leak.cpp:3:.*engine/leak.cpp:4:.*engine/leak.cpp:5:.*engine/leak.cpp:6:.*engine/leak.cpp:7:.*engine/leak.cpp:8:.*engine/leak.cpp:9:.*engine/leak.cpp:11:.*engine/leak.cpp:12:.*engine/win_leak.cpp:1:.*engine/win_leak.cpp:2:.*engine/win_leak.cpp:3:.*engine/win_leak.cpp:4: .*C:.w.[$][{]x[}].*tools/tool.cpp:1:.*stale entry engine/foundation/io/linux/.*16 problem")

# A clean tree passes: the backend directory is allowed, comments, strings, member calls, file-layer functions and SIGNAL-SAFE regions are not violations.
file_access_test(file_access_check_clean ${FILE_ACCESS_FIXTURES}/good ${FILE_ACCESS_FIXTURES}/good/allowlist.txt)
# A stale allow-list entry fails, and so does an entry without a reason.
file_access_test(file_access_check_stale ${FILE_ACCESS_FIXTURES}/good ${FILE_ACCESS_FIXTURES}/good/stale_allowlist.txt)
set_tests_properties(file_access_check_stale PROPERTIES WILL_FAIL TRUE)
file_access_test(file_access_check_stale_message ${FILE_ACCESS_FIXTURES}/good ${FILE_ACCESS_FIXTURES}/good/stale_allowlist.txt)
set_tests_properties(file_access_check_stale_message PROPERTIES PASS_REGULAR_EXPRESSION "stale entry engine/app/")
file_access_test(file_access_check_no_reason ${FILE_ACCESS_FIXTURES}/good ${FILE_ACCESS_FIXTURES}/good/no_reason_allowlist.txt)
set_tests_properties(file_access_check_no_reason PROPERTIES WILL_FAIL TRUE)

engine_label_tests(file_access_check file_access_check_planted file_access_check_planted_count file_access_check_clean
                   file_access_check_stale file_access_check_stale_message file_access_check_no_reason)
