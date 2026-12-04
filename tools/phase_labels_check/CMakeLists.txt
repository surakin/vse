# The check that every test carries exactly one phase label and that the phase map is in step with the build (the flavors each phase has,
# no unused line, no phase above the current one). A C++ program since Phase 29 Day 530 (it was tests/phase_labels/check.cmake).
add_executable(phase_labels_check main.cpp)
target_compile_options(phase_labels_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(phase_labels_check PRIVATE gate_support vsebuild_lib)
