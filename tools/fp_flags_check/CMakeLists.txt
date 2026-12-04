# The floating-point flag check: no compile command turns on fast-math or an FMA contraction, which the physics step's determinism
# forbids. A C++ program since Phase 29 Day 529 (it was tests/physics/fp_flags_check.cmake over cmake/EngineFpCheck.cmake).
add_executable(fp_flags_check main.cpp)
target_compile_options(fp_flags_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(fp_flags_check PRIVATE gate_support)
