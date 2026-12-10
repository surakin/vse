# vsebuild: the engine's own build tool (Phase 29), built here while CMake and the tool coexist. bootstrap.sh and bootstrap.ps1
# build it without CMake from bootstrap.cpp, which this file never compiles. The command layer is a library so the unit tests
# (tests/vsebuild) link it, once per sanitizer flavor.
set(VSEBUILD_LIB_SOURCES cli.cpp text_fields.cpp configurations.cpp buildfile/build_file.cpp scan/scan.cpp deps/depfile.cpp toolchain/host.cpp
    toolchain/toolchain.cpp probe/pc_file.cpp probe/probes.cpp probe/cache.cpp probe/syslib_names.cpp
    exec/build_graph.cpp exec/build_state.cpp exec/clean.cpp exec/executor.cpp exec/files.cpp install/install.cpp editor/vscode.cpp
    rules/build_paths.cpp rules/commands.cpp rules/plan.cpp compare/compare.cpp
    test/catalog.cpp test/git_state.cpp test/phase_map.cpp test/process_run.cpp test/regex.cpp test/runner.cpp test/selection.cpp)
if(WIN32)
  list(APPEND VSEBUILD_LIB_SOURCES windows/registry_windows.cpp  # the registry reads of the compiler discovery
       windows/test_mode_windows.cpp)  # the error mode of the test runner's children
endif()
# The module map and include graph (graph/), shared with tools/module_deps_check.
set(VSEBUILD_GRAPH_SOURCES graph/module_map.cpp graph/include_scan.cpp graph/deps_check.cpp)

set(_vsebuild_flavors "")
if(ENGINE_HAVE_ASAN)
  list(APPEND _vsebuild_flavors "_asan")
endif()
if(ENGINE_HAVE_TSAN)
  list(APPEND _vsebuild_flavors "_tsan")
endif()
foreach(suffix "" ${_vsebuild_flavors})
  add_library(vsebuild_graph${suffix} STATIC ${VSEBUILD_GRAPH_SOURCES})
  target_include_directories(vsebuild_graph${suffix} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(vsebuild_graph${suffix} PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
  target_link_libraries(vsebuild_graph${suffix} PUBLIC foundation_io${suffix})
  add_library(vsebuild_lib${suffix} STATIC ${VSEBUILD_LIB_SOURCES})
  target_include_directories(vsebuild_lib${suffix} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(vsebuild_lib${suffix} PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
  target_link_libraries(vsebuild_lib${suffix} PUBLIC vsebuild_graph${suffix} foundation_settings${suffix} jobs${suffix} kwsys_regex)
endforeach()

add_executable(vsebuild main.cpp)
target_compile_options(vsebuild PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(vsebuild PRIVATE vsebuild_lib)
