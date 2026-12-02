# KWSys's regular expression (https://gitlab.kitware.com/utils/kwsys, the copy in CMake's Source/kwsys), vendored: see VENDORED.md. One static
# library in the plain flavor; only tools/vsebuild uses it (through tools/vsebuild/test/regex.cpp).
cmake_minimum_required(VERSION 3.20)

add_library(kwsys_regex STATIC RegularExpression.cpp)
target_include_directories(kwsys_regex PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(kwsys_regex PROPERTIES UNITY_BUILD OFF POSITION_INDEPENDENT_CODE ON)
# Third-party code: its warnings are not ours to fix. Warnings off for this target only.
if(MSVC AND NOT ENGINE_CLANG_CL)
  target_compile_options(kwsys_regex PRIVATE /w)
else()
  target_compile_options(kwsys_regex PRIVATE -w)
endif()
