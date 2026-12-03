#The support the source gates share(Phase 29 Day 527) : files in a fixed order, the allow list,                        \
    the code of a line without its
#comments, and the problem report.A static library of the gates written in C++;                                        \
    the gates that are still CMake scripts do not use it.
add_library(gate_support STATIC gate_support.cpp)
    target_include_directories(gate_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR} / tools / vsebuild)
        target_compile_options(gate_support PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
            target_link_libraries(gate_support PUBLIC foundation_io)
