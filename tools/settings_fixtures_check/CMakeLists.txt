# Settings schema fixture check: see main.cpp. Registered as ctest cases (label: settings). A C++ program since Phase 29 Day 528 (it was check.cmake; the two gave the same report on the tree and on every fixture).
add_executable(settings_fixtures_check main.cpp)
target_compile_options(settings_fixtures_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(settings_fixtures_check PRIVATE gate_support)
set(FIXTURES ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)

add_test(NAME settings_fixtures COMMAND settings_fixtures_check --root ${CMAKE_SOURCE_DIR})
set_tests_properties(settings_fixtures PROPERTIES LABELS settings)
add_test(NAME settings_fixtures_clean COMMAND settings_fixtures_check --root ${FIXTURES}/good)
set_tests_properties(settings_fixtures_clean PROPERTIES LABELS settings)
add_test(NAME settings_fixtures_planted COMMAND settings_fixtures_check --root ${FIXTURES}/bad)
set_tests_properties(settings_fixtures_planted PROPERTIES LABELS settings WILL_FAIL TRUE)
add_test(NAME settings_fixtures_planted_message COMMAND settings_fixtures_check --root ${FIXTURES}/bad)
set_tests_properties(settings_fixtures_planted_message PROPERTIES LABELS settings PASS_REGULAR_EXPRESSION "the fixture planted_v1.cfg .* is missing.*tests/settings/migration_test.cpp does not load the fixture planted_v1.cfg.*planted_v2.cfg is not listed.*4 problem")

engine_label_tests(settings_fixtures settings_fixtures_clean settings_fixtures_planted settings_fixtures_planted_message)
