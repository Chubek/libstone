# Embedding ABI test fixtures: the C11 value-transport test and the
# two-translation-unit ODR/C-ABI test.
#
# `CMakeLists.txt` globs only `tests/*_test.cpp`, which cannot express a
# multi-object target or a pure-C translation unit. This fixture adds both
# without touching the glob. Two supported integration paths:
#
#   1. In-tree (the CMakeLists.txt owner adds one line after the per-test
#      loop):
#          include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_abi.cmake)
#      The fixture is then a no-op unless BUILD_TESTING is on.
#
#   2. Out-of-tree development builds, with no edit to CMakeLists.txt:
#          cmake -DCMAKE_PROJECT_INCLUDE="$PWD/cmake/embed_abi.cmake" -S . -B build
#      Injected after `project()`, the fixture defers itself until the end of
#      the top-level directory, when the interface target, the quality helper
#      and CTest are all defined.
#
# The two targets are development-only; like every other test they are not
# part of the installed consumer interface.

cmake_minimum_required(VERSION 3.20)

function(ccamr_embed_abi_fixture)
  if(NOT BUILD_TESTING)
    return()
  endif()
  if(TARGET ccamr_embed_c AND TARGET ccamr_embed_two_unit)
    return()  # already registered
  endif()

  set(sources ${CMAKE_CURRENT_SOURCE_DIR})

  # --- target 1: C11 value transport + C ABI, linked with one C++ shim TU ---
  add_library(ccamr_embed_c_shim OBJECT ${sources}/tests/embed_test.cpp)
  target_link_libraries(ccamr_embed_c_shim PRIVATE Headstone::CCAMR)
  target_compile_definitions(ccamr_embed_c_shim PRIVATE CCAMR_EMBED_C_SHIM)
  if(COMMAND ccamr_quality_flags)
    ccamr_quality_flags(ccamr_embed_c_shim)
  endif()

  add_executable(ccamr_embed_c ${sources}/tests/embed_c_test.c
    $<TARGET_OBJECTS:ccamr_embed_c_shim>)
  target_link_libraries(ccamr_embed_c PRIVATE Headstone::CCAMR)
  target_compile_features(ccamr_embed_c PRIVATE c_std_11)
  set_target_properties(ccamr_embed_c PROPERTIES LINKER_LANGUAGE CXX)
  # Task requirement: the C test TU is always built with these flags, whether
  # or not CCAMR_STRICT is requested.
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(ccamr_embed_c PRIVATE -Wall -Wextra -Werror)
  endif()
  add_test(NAME embed_c COMMAND ccamr_embed_c)

  # --- target 2: two translation units against the real headers ------------
  add_library(ccamr_embed_unit_b OBJECT ${sources}/tests/embed_test.cpp)
  target_link_libraries(ccamr_embed_unit_b PRIVATE Headstone::CCAMR)
  target_compile_definitions(ccamr_embed_unit_b PRIVATE CCAMR_EMBED_UNIT_B)
  if(COMMAND ccamr_quality_flags)
    ccamr_quality_flags(ccamr_embed_unit_b)
  endif()

  add_executable(ccamr_embed_two_unit ${sources}/tests/embed_test.cpp
    $<TARGET_OBJECTS:ccamr_embed_unit_b>)
  target_link_libraries(ccamr_embed_two_unit PRIVATE Headstone::CCAMR)
  target_compile_definitions(ccamr_embed_two_unit PRIVATE CCAMR_EMBED_TWO_UNIT)
  if(COMMAND ccamr_quality_flags)
    ccamr_quality_flags(ccamr_embed_two_unit)
  endif()
  add_test(NAME embed_two_unit COMMAND ccamr_embed_two_unit)
endfunction()

# C is enabled here, not in CMakeLists.txt, so the consumer-facing project
# language set stays C++-only when this fixture is absent. `enable_language`
# is only legal while a directory is being processed, never inside deferred
# execution, so it happens up front.
enable_language(C)

if(CMAKE_PROJECT_INCLUDE AND
   CMAKE_PROJECT_INCLUDE STREQUAL CMAKE_CURRENT_LIST_FILE)
  # Injected after project(): the interface target and CTest are not defined
  # yet, so wait until the top-level directory is fully processed.
  cmake_language(DEFER CALL ccamr_embed_abi_fixture)
else()
  ccamr_embed_abi_fixture()
endif()
