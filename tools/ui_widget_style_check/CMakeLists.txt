# UI widget style gate: see main.cpp. Registered as ctest cases (label: ui). A C++ program since Phase 29 Day 528 (it was check.cmake; the two gave the same report on the tree and on every fixture).
add_executable(ui_widget_style_check main.cpp)
target_compile_options(ui_widget_style_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(ui_widget_style_check PRIVATE gate_support)
set(FIXTURES ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)

add_test(NAME ui_widget_style_check COMMAND ui_widget_style_check --root ${CMAKE_SOURCE_DIR})
set_tests_properties(ui_widget_style_check PROPERTIES LABELS ui)
add_test(NAME ui_widget_style_check_planted COMMAND ui_widget_style_check --root ${FIXTURES}/bad)
set_tests_properties(ui_widget_style_check_planted PROPERTIES LABELS ui WILL_FAIL TRUE)
add_test(NAME ui_widget_style_check_planted_count COMMAND ui_widget_style_check --root ${FIXTURES}/bad)
set_tests_properties(ui_widget_style_check_planted_count PROPERTIES LABELS ui PASS_REGULAR_EXPRESSION "bad.cpp:2: a color literal.*bad.cpp:3: a number of 3 or more.*bad.cpp:4: a number of 3 or more.*3 violation")
add_test(NAME ui_widget_style_check_clean COMMAND ui_widget_style_check --root ${FIXTURES}/good)
set_tests_properties(ui_widget_style_check_clean PROPERTIES LABELS ui)

engine_label_tests(ui_widget_style_check ui_widget_style_check_planted ui_widget_style_check_planted_count ui_widget_style_check_clean)
