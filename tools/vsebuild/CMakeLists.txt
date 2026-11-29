# vsebuild: the engine's own build tool (Phase 29), built here while CMake and the tool coexist. bootstrap.sh and bootstrap.ps1
# build it without CMake from bootstrap.cpp, which this file never compiles. The command layer is a library so the unit tests
# (tests/vsebuild) link it, once per sanitizer flavor.
set(VSEBUILD_LIB_SOURCES cli.cpp)

set(_vsebuild_flavors "")
if(ENGINE_HAVE_ASAN)
  list(APPEND _vsebuild_flavors "_asan")
endif()
if(ENGINE_HAVE_TSAN)
  list(APPEND _vsebuild_flavors "_tsan")
endif()
foreach(suffix "" ${_vsebuild_flavors})
  add_library(vsebuild_lib${suffix} STATIC ${VSEBUILD_LIB_SOURCES})
  target_include_directories(vsebuild_lib${suffix} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(vsebuild_lib${suffix} PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
  target_link_libraries(vsebuild_lib${suffix} PUBLIC foundation_base${suffix})
endforeach()

add_executable(vsebuild main.cpp)
target_compile_options(vsebuild PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(vsebuild PRIVATE vsebuild_lib)
