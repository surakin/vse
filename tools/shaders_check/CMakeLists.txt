# The shader tests: the committed .spv.inc, .refl.inc and .perm.inc files equal what slangc and shader_mint make now (shaders_check), and every
# shader compiles to HLSL and Metal Shading Language (shaders_portability). A C++ program since Phase 29 Day 529 (they were
# shaders/check.cmake and shaders/portability.cmake, with the naming functions of shaders/names.cmake).
add_executable(shaders_check main.cpp)
target_compile_options(shaders_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(shaders_check PRIVATE gate_support)
