# Documentation phase gate: see main.cpp. Registered as ctest cases (label: docs_phase). A C++ program since Phase 29 Day 528 (it was check.cmake; the two gave the same report on the tree and on every fixture).
add_executable(docs_phase_check main.cpp)
target_compile_options(docs_phase_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(docs_phase_check PRIVATE gate_support)
set(FIXTURES ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)

add_test(NAME docs_phase_check COMMAND docs_phase_check --root ${CMAKE_SOURCE_DIR})
set_tests_properties(docs_phase_check PROPERTIES LABELS docs_phase)
add_test(NAME docs_phase_check_planted COMMAND docs_phase_check --root ${FIXTURES}/bad)
set_tests_properties(docs_phase_check_planted PROPERTIES LABELS docs_phase WILL_FAIL TRUE)
add_test(NAME docs_phase_check_planted_count COMMAND docs_phase_check --root ${FIXTURES}/bad)
set_tests_properties(docs_phase_check_planted_count PROPERTIES LABELS docs_phase PASS_REGULAR_EXPRESSION "docs/guide/page.md:1:.*docs/guide/page.md:3:.*engine/leak.h:1:.*engine/leak.h:3:.*4 problem")
add_test(NAME docs_phase_check_clean COMMAND docs_phase_check --root ${FIXTURES}/good)
set_tests_properties(docs_phase_check_clean PROPERTIES LABELS docs_phase)

engine_label_tests(docs_phase_check docs_phase_check_planted docs_phase_check_planted_count docs_phase_check_clean)
