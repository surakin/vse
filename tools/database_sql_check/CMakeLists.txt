# SQL text gate: see main.cpp. Registered as ctest cases (label: database). A C++ program since Phase 29 Day 528 (it was check.cmake; the two gave the same report on the tree and on every fixture).
add_executable(database_sql_check main.cpp)
target_compile_options(database_sql_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(database_sql_check PRIVATE gate_support)
set(FIXTURES ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)

add_test(NAME database_sql_check COMMAND database_sql_check --root ${CMAKE_SOURCE_DIR})
set_tests_properties(database_sql_check PROPERTIES LABELS database)
add_test(NAME database_sql_check_planted COMMAND database_sql_check --root ${FIXTURES}/bad --allowlist ${FIXTURES}/good/allowlist.txt)
set_tests_properties(database_sql_check_planted PROPERTIES LABELS database WILL_FAIL TRUE)
add_test(NAME database_sql_check_planted_message COMMAND database_sql_check --root ${FIXTURES}/bad --allowlist ${FIXTURES}/good/allowlist.txt)
set_tests_properties(database_sql_check_planted_message PROPERTIES LABELS database PASS_REGULAR_EXPRESSION "engine/leak.cpp:2:.*engine/leak.cpp:4:.*3 problem")
add_test(NAME database_sql_check_clean COMMAND database_sql_check --root ${FIXTURES}/good --allowlist ${FIXTURES}/good/allowlist.txt)
set_tests_properties(database_sql_check_clean PROPERTIES LABELS database)
add_test(NAME database_sql_check_stale COMMAND database_sql_check --root ${FIXTURES}/good --allowlist ${FIXTURES}/good/stale_allowlist.txt)
set_tests_properties(database_sql_check_stale PROPERTIES LABELS database WILL_FAIL TRUE)
add_test(NAME database_sql_check_stale_message COMMAND database_sql_check --root ${FIXTURES}/good --allowlist ${FIXTURES}/good/stale_allowlist.txt)
set_tests_properties(database_sql_check_stale_message PROPERTIES LABELS database PASS_REGULAR_EXPRESSION "stale entry engine/gone/")
add_test(NAME database_sql_check_no_reason COMMAND database_sql_check --root ${FIXTURES}/good --allowlist ${FIXTURES}/good/no_reason_allowlist.txt)
set_tests_properties(database_sql_check_no_reason PROPERTIES LABELS database WILL_FAIL TRUE)

# A line that ends in a backslash does not join the next one: the hit is reported on its own line (the script's list parsing joined them and
# numbered the lines after it wrong).
add_test(NAME database_sql_check_continued COMMAND database_sql_check --root ${FIXTURES}/continued --allowlist ${FIXTURES}/good/allowlist.txt)
set_tests_properties(database_sql_check_continued PROPERTIES LABELS database PASS_REGULAR_EXPRESSION "engine/macro.cpp:3:")

engine_label_tests(database_sql_check database_sql_check_planted database_sql_check_planted_message database_sql_check_clean database_sql_check_stale database_sql_check_stale_message database_sql_check_no_reason database_sql_check_continued)
