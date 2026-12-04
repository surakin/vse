# ABI gate: see main.cpp. A C++ program since Phase 29 Day 528 (it was check.cmake; the two gave the same report on the tree and on every fixture). Registered as ctest cases (label: engine_library).
add_executable(abi_check main.cpp)
target_compile_options(abi_check PRIVATE ${ENGINE_PRODUCTION_COMPILE_OPTIONS})
target_link_libraries(abi_check PRIVATE gate_support)
set(F ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)

# The C compiler of the header check. On Windows (Day 354) the toolchain file gives the system include directories as compile flags, which a
# compiler started from a test does not see: they are passed, `|`-separated, as C_SYSTEM_INCLUDES.
set(_c_compiler --c-compiler ${CMAKE_C_COMPILER})
if(ENGINE_WINDOWS_INCLUDE_DIRS)
  string(REPLACE ";" "|" _c_includes "${ENGINE_WINDOWS_INCLUDE_DIRS}")
  list(APPEND _c_compiler --c-system-includes "${_c_includes}")
endif()

# The real tree: the export list agrees with the version header and, through git, with the last commit's list; the C API header (Day 346) holds no C++.
set(_real_header "")
if(EXISTS ${CMAKE_SOURCE_DIR}/include/engine/engine_c.h)
  set(_real_header --c-header ${CMAKE_SOURCE_DIR}/include/engine/engine_c.h ${_c_compiler})
endif()
add_test(NAME abi_check COMMAND abi_check --exports ${CMAKE_SOURCE_DIR}/abi/engine.exports
         --version-header ${CMAKE_SOURCE_DIR}/include/engine/engine_abi_version.h --git-root ${CMAKE_SOURCE_DIR} ${_real_header})

# The built library exports exactly the list, in every flavor (ENGINE_BUILD_SHARED, Linux); skipped stubs otherwise.
foreach(suffix "" "_asan" "_tsan")
  set(flavor_label "")
  if(suffix STREQUAL "_asan")
    set(flavor_label asan)
  elseif(suffix STREQUAL "_tsan")
    set(flavor_label tsan)
  endif()
  if(ENGINE_BUILD_SHARED AND TARGET engine${suffix} AND CMAKE_SYSTEM_NAME STREQUAL "Windows" AND EXISTS "${ENGINE_MSVC_BIN}/dumpbin.exe")
    # Windows (Day 354): the DLL's export table, through dumpbin (both compilers: the toolchain files find MSVC's tools).
    add_test(NAME abi_check_library${suffix} COMMAND abi_check --exports ${CMAKE_SOURCE_DIR}/abi/engine.exports
             --version-header ${CMAKE_SOURCE_DIR}/include/engine/engine_abi_version.h --library $<TARGET_FILE:engine${suffix}>
             --dumpbin ${ENGINE_MSVC_BIN}/dumpbin.exe)
  elseif(ENGINE_BUILD_SHARED AND TARGET engine${suffix} AND CMAKE_NM)
    set(_nm_style "")
    if(APPLE)
      set(_nm_style --nm-style macho)
    endif()
    add_test(NAME abi_check_library${suffix} COMMAND abi_check --exports ${CMAKE_SOURCE_DIR}/abi/engine.exports
             --version-header ${CMAKE_SOURCE_DIR}/include/engine/engine_abi_version.h --library $<TARGET_FILE:engine${suffix}> --nm ${CMAKE_NM} ${_nm_style})
  else()
    add_test(NAME abi_check_library${suffix} COMMAND ${CMAKE_COMMAND} -E echo "skipped: no engine${suffix} library in this configuration (ENGINE_BUILD_SHARED is OFF, or the platform builds it on a later day)")
    set_tests_properties(abi_check_library${suffix} PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: ")
  endif()
  set_tests_properties(abi_check_library${suffix} PROPERTIES LABELS "engine_library;${flavor_label}")
  list(APPEND ABI_LIBRARY_TESTS abi_check_library${suffix})
endforeach()

function(abi_case name expect_fail message)
  add_test(NAME abi_check_${name} COMMAND abi_check ${ARGN})
  if(expect_fail)
    # The message says why; a second run of the same case must also exit non-zero (a regex match alone ignores the exit code).
    set_tests_properties(abi_check_${name} PROPERTIES PASS_REGULAR_EXPRESSION "${message}")
    add_test(NAME abi_check_${name}_exits COMMAND abi_check ${ARGN})
    set_tests_properties(abi_check_${name}_exits PROPERTIES WILL_FAIL TRUE)
    list(APPEND ABI_CASES abi_check_${name}_exits)
  endif()
  list(APPEND ABI_CASES abi_check_${name})
  set(ABI_CASES ${ABI_CASES} PARENT_SCOPE)
endfunction()

# Clean: an added symbol with a minor bump, a library that matches, a header that is C.
abi_case(clean FALSE "" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --previous ${F}/prev_1_0.exports --nm-output ${F}/nm_good.txt
         --c-header ${F}/header_ok.h ${_c_compiler})
# A comment may hold a semicolon and brackets; a nested conditional inside the C++ block and an `#else` branch are read right.
abi_case(comment_semicolon FALSE "" --exports ${F}/comment_semicolon.exports --version-header ${F}/version_1_1.h)
abi_case(header_nested FALSE "" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --c-header ${F}/header_nested.h)
# Before the first release (`status unreleased`) a removal and a lower version are allowed.
abi_case(unreleased FALSE "" --exports ${F}/unreleased_1_0.exports --version-header ${F}/version_1_0.h --previous ${F}/prev_1_1_two.exports)
# Planted violations, each reported by name.
abi_case(bad_symbol_name TRUE "not a version line or a symbol name: bad-name" --exports ${F}/bad_name.exports --version-header ${F}/version_1_0.h)
abi_case(header_else_branch TRUE "header_else_bad.h:6: a C\\+\\+ token" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --c-header ${F}/header_else_bad.h)
abi_case(version_mismatch TRUE "says 1.0 but .* says 1.1" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_0.h)
abi_case(library_extra TRUE "exports leaked, which abi/engine.exports does not list" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --nm-output ${F}/nm_extra.txt)
# Mach-O (Day 355): `nm -gU` lines with the `_` prefix, read the same way; a leaked C++ symbol is named without the prefix.
abi_case(clean_macho FALSE "" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --nm-output ${F}/nm_good_macho.txt --nm-style macho)
abi_case(library_extra_macho TRUE "exports _ZN6leaked1fEv, which abi/engine.exports does not list" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --nm-output ${F}/nm_extra_macho.txt --nm-style macho)
# The dumpbin reader (Windows' export table, Day 354) on its recorded output, on every platform: a match, and a leak named.
abi_case(dumpbin_good FALSE "" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --dumpbin-output ${F}/dumpbin_good.txt)
abi_case(dumpbin_extra TRUE "exports leaked, which abi/engine.exports does not list" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --dumpbin-output ${F}/dumpbin_extra.txt)
abi_case(library_missing TRUE "lists beta, which the library does not export" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --nm-output ${F}/nm_missing.txt)
abi_case(added_without_bump TRUE "exports added \\(beta\\) without a minor version bump" --exports ${F}/two_1_0.exports --version-header ${F}/version_1_0.h --previous ${F}/prev_1_0.exports)
abi_case(removed_without_major TRUE "exports removed \\(beta\\) without a major version bump" --exports ${F}/one_1_2.exports --version-header ${F}/version_1_2.h --previous ${F}/prev_1_1_two.exports)
abi_case(version_down TRUE "the ABI version went down: 1.3 to 1.0" --exports ${F}/one_1_0.exports --version-header ${F}/version_1_0.h --previous ${F}/prev_1_3.exports)
abi_case(header_cpp TRUE "header_cpp.h:3: a C\\+\\+ token" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --c-header ${F}/header_cpp.h)
abi_case(header_scope TRUE "header_scope.h:4: a C\\+\\+ token" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --c-header ${F}/header_scope.h)
abi_case(header_not_c TRUE "is not valid C11" --exports ${F}/good_1_1.exports --version-header ${F}/version_1_1.h --c-header ${F}/header_not_c.h ${_c_compiler})

set_tests_properties(abi_check ${ABI_CASES} PROPERTIES LABELS "engine_library")
engine_label_tests(abi_check ${ABI_LIBRARY_TESTS} ${ABI_CASES})
