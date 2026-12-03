# Raw new/delete gate: see main.cpp. Registered as ctest cases (label: arrays). A C++ program since Phase 29 Day 527 (it was check.cmake; the two gave the same report on the tree and on every fixture).
add_executable(raw_new_check main.cpp)
target_compile_options(raw_new_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(raw_new_check PRIVATE gate_support)
set(RAW_NEW_FIXTURES ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)

function(raw_new_test name root)
  add_test(NAME ${name} COMMAND raw_new_check --root ${root})
  set_tests_properties(${name} PROPERTIES LABELS arrays)
endfunction()

# The real tree must be clean.
raw_new_test(raw_new_check ${CMAKE_SOURCE_DIR})

# Planted violations (new, new[], nothrow new, delete, delete[]) must be reported; a clean tree with the foundation allocators
# and mentions in comments must pass.
raw_new_test(raw_new_check_planted ${RAW_NEW_FIXTURES}/bad)
set_tests_properties(raw_new_check_planted PROPERTIES WILL_FAIL TRUE)
raw_new_test(raw_new_check_planted_count ${RAW_NEW_FIXTURES}/bad)
set_tests_properties(raw_new_check_planted_count PROPERTIES
  PASS_REGULAR_EXPRESSION "engine/leak.cpp:3.*engine/leak.cpp:4.*engine/leak.cpp:5.*engine/leak.cpp:6.*engine/leak.cpp:7.*engine/leak.cpp:10.*engine/leak.cpp:13.*engine/leak.cpp:14.*engine/leak.cpp:15.*engine/leak.cpp:18.*engine/leak.cpp:19.*engine/leak.cpp:20.*engine/leak.cpp:22.*13 violation")
raw_new_test(raw_new_check_clean ${RAW_NEW_FIXTURES}/good)

# Phase labels (tests/phases.txt).
engine_label_tests(raw_new_check raw_new_check_planted raw_new_check_planted_count raw_new_check_clean)
