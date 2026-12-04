# The tool tests of asset_mint (Phase 22 Day 333): the tool over a copy of tests/asset/mint_sample. A C++ program since Phase 29
# Day 528 (they were check_mint.cmake, run with cmake -P).
add_executable(asset_mint_check main.cpp)
target_compile_options(asset_mint_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(asset_mint_check PRIVATE gate_support)
foreach(mode mint verify incremental bad_source edit target gltf)
  add_test(NAME asset_mint_${mode} COMMAND asset_mint_check --sample ${CMAKE_SOURCE_DIR}/tests/asset/mint_sample
           --work ${CMAKE_CURRENT_BINARY_DIR}/test_${mode} --mode ${mode})
  set_tests_properties(asset_mint_${mode} PROPERTIES LABELS "asset" TIMEOUT 120)
  engine_label_tests(asset_mint_${mode})
endforeach()
