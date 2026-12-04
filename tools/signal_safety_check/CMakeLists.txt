# Signal-safety gate: see main.cpp. Registered as ctest cases (label: debug). A C++ program since Phase 29 Day 528 (it was check.cmake; the two gave the same report on the tree and on every fixture).
add_executable(signal_safety_check main.cpp)
target_compile_options(signal_safety_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(signal_safety_check PRIVATE gate_support)
set(FIXTURES ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)

add_test(NAME signal_safety_check COMMAND signal_safety_check --root ${CMAKE_SOURCE_DIR})
set_tests_properties(signal_safety_check PROPERTIES LABELS debug)
add_test(NAME signal_safety_check_planted COMMAND signal_safety_check --root ${FIXTURES}/bad)
set_tests_properties(signal_safety_check_planted PROPERTIES LABELS debug WILL_FAIL TRUE)
add_test(NAME signal_safety_check_planted_count COMMAND signal_safety_check --root ${FIXTURES}/bad)
set_tests_properties(signal_safety_check_planted_count PROPERTIES LABELS debug PASS_REGULAR_EXPRESSION "'malloc' in signal-safe.*'snprintf' in signal-safe.*'new' in signal-safe.*'Log' in signal-safe.*'std::string' in signal-safe.*'mutex' in signal-safe.*never closed.*'HeapAlloc' in signal-safe.*'EnterCriticalSection' in signal-safe.*'wsprintfW' in signal-safe.*'AcquireSRWLockExclusive' in signal-safe.*12 violation")
add_test(NAME signal_safety_check_clean COMMAND signal_safety_check --root ${FIXTURES}/good)
set_tests_properties(signal_safety_check_clean PROPERTIES LABELS debug)

engine_label_tests(signal_safety_check signal_safety_check_planted signal_safety_check_planted_count signal_safety_check_clean)
