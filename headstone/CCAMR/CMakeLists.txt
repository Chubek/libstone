cmake_minimum_required(VERSION 3.20)
project(CCAMR VERSION 0.1.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  include(CTest)
endif()

# ---------------------------------------------------------------------------
# Consumer-facing interface target. Consumers need only include/ccamr and the
# C++17 standard library; no warning/sanitizer flags or tool dependencies leak
# through this target.
# ---------------------------------------------------------------------------
add_library(ccamr INTERFACE)
add_library(Headstone::CCAMR ALIAS ccamr)
set_target_properties(ccamr PROPERTIES EXPORT_NAME CCAMR)
target_compile_features(ccamr INTERFACE cxx_std_17)
target_include_directories(ccamr INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

install(TARGETS ccamr EXPORT CCAMRTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT CCAMRTargets NAMESPACE Headstone:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CCAMR)
configure_package_config_file(cmake/CCAMRConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/CCAMRConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CCAMR)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/CCAMRConfigVersion.cmake
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/CCAMRConfig.cmake
              ${CMAKE_CURRENT_BINARY_DIR}/CCAMRConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CCAMR)
configure_file(cmake/CCAMR.pc.in ${CMAKE_CURRENT_BINARY_DIR}/CCAMR.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/CCAMR.pc DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)

# ---------------------------------------------------------------------------
# Quality options. All tool targets are development-only and never part of the
# installed consumer interface.
# ---------------------------------------------------------------------------
option(CCAMR_BUILD_EXAMPLES "Build CCAMR examples" ON)
option(CCAMR_BUILD_CLI "Build the optional CCAMR command-line tool" OFF)
option(CCAMR_BUILD_REPL "Build the optional CCAMR linewise REPL" OFF)
option(CCAMR_BUILD_ICCAMR "Build the optional CCAMR REPLGen console" OFF)
option(CCAMR_STRICT "Enable -Wall -Wextra -Wpedantic -Werror for first-party targets" OFF)
set(CCAMR_SANITIZE "" CACHE STRING "Sanitizer list for first-party targets, e.g. address,undefined")
option(CCAMR_BUILD_FUZZERS "Build clang libFuzzer targets (development only)" OFF)
set(CCAMR_LUA_TESTS_DIR "" CACHE PATH
  "Optional path to a legally obtained Lua 5.4 official test suite (development only)")
set(CCAMR_LUA_TESTS_MANIFEST
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/conformance/upstream_manifest.txt" CACHE FILEPATH
  "Upstream-suite differential manifest used with CCAMR_LUA_TESTS_DIR")
set(CCAMR_FUZZ_SMOKE_RUNS "5000" CACHE STRING
  "libFuzzer -runs budget for the CTest smoke fuzz test")
option(CCAMR_FUZZ_LONG "Register the bounded long-run libFuzzer CTest test" OFF)
set(CCAMR_FUZZ_LONG_SECONDS "60" CACHE STRING
  "libFuzzer -max_total_time budget for the opt-in long-run CTest test")

function(ccamr_quality_flags target)
  if(CCAMR_STRICT AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  if(CCAMR_SANITIZE)
    target_compile_options(${target} PRIVATE -fsanitize=${CCAMR_SANITIZE} -fno-omit-frame-pointer)
    target_link_options(${target} PRIVATE -fsanitize=${CCAMR_SANITIZE})
  endif()
endfunction()

# Sanitizer configurations are only meaningful on GCC/Clang. Fail loudly at
# configure time instead of letting the build fail halfway through.
if(CCAMR_SANITIZE)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    message(FATAL_ERROR "CCAMR_SANITIZE requires a GCC or Clang compiler")
  endif()
  message(STATUS "CCAMR sanitizers: ${CCAMR_SANITIZE}")
endif()

# ---------------------------------------------------------------------------
# Every public header must compile standalone under the strict flags.
# ---------------------------------------------------------------------------
file(GLOB CCAMR_PUBLIC_HEADERS CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/include/ccamr/*.hpp)
set(CCAMR_HEADER_CHECK_DIR ${CMAKE_CURRENT_BINARY_DIR}/header_checks)
file(MAKE_DIRECTORY ${CCAMR_HEADER_CHECK_DIR})
set(CCAMR_HEADER_CHECK_SOURCES)
foreach(header IN LISTS CCAMR_PUBLIC_HEADERS)
  get_filename_component(header_name ${header} NAME)
  set(source ${CCAMR_HEADER_CHECK_DIR}/${header_name}.cpp)
  file(WRITE ${source} "#include <ccamr/${header_name}>\n")
  list(APPEND CCAMR_HEADER_CHECK_SOURCES ${source})
endforeach()
if(CCAMR_HEADER_CHECK_SOURCES)
  add_library(ccamr_header_checks OBJECT ${CCAMR_HEADER_CHECK_SOURCES})
  target_include_directories(ccamr_header_checks PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_compile_features(ccamr_header_checks PRIVATE cxx_std_17)
  ccamr_quality_flags(ccamr_header_checks)
endif()

if(CCAMR_BUILD_EXAMPLES)
  add_executable(ccamr_example examples/basic.cpp)
  target_link_libraries(ccamr_example PRIVATE Headstone::CCAMR)
  ccamr_quality_flags(ccamr_example)
endif()

if(CCAMR_BUILD_CLI)
  add_executable(ccamr_cli tools/cli.cpp)
  target_link_libraries(ccamr_cli PRIVATE Headstone::CCAMR ${CMAKE_DL_LIBS})
  ccamr_quality_flags(ccamr_cli)
endif()

if(CCAMR_BUILD_REPL)
  add_executable(ccamr_repl tools/repl.cpp)
  target_link_libraries(ccamr_repl PRIVATE Headstone::CCAMR)
  ccamr_quality_flags(ccamr_repl)
endif()

if(CCAMR_BUILD_ICCAMR)
  add_subdirectory(repl)
endif()

# Differential-conformance driver: development-only, but built by the default
# test gate so the corpus runs even when the optional CLI is not requested.
if(BUILD_TESTING)
  add_executable(ccamr_conformance_driver tools/conformance_driver.cpp)
  target_link_libraries(ccamr_conformance_driver PRIVATE Headstone::CCAMR)
  ccamr_quality_flags(ccamr_conformance_driver)
endif()

if(CCAMR_BUILD_FUZZERS)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "CCAMR_BUILD_FUZZERS requires clang (libFuzzer)")
  endif()
  add_executable(ccamr_fuzz_compile tools/fuzz_compile.cpp)
  target_link_libraries(ccamr_fuzz_compile PRIVATE Headstone::CCAMR)
  target_compile_options(ccamr_fuzz_compile PRIVATE
    -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer -g)
  target_link_options(ccamr_fuzz_compile PRIVATE
    -fsanitize=fuzzer,address,undefined)
  ccamr_quality_flags(ccamr_fuzz_compile)

  # Bounded smoke run only when libFuzzer is genuinely available (clang).
  # Seeds are copied to the build tree because libFuzzer writes new units into
  # its corpus directory; the source tree must stay clean.
  if(BUILD_TESTING)
    file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/tests/conformance/fuzz_seeds
      DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/fuzz_corpus)
    add_test(NAME ccamr_fuzz_smoke
      COMMAND ccamr_fuzz_compile
        -runs=${CCAMR_FUZZ_SMOKE_RUNS}
        -seed=1729
        -max_len=8192
        -timeout=10
        -rss_limit_mb=2048
        -print_final_stats=1
        ${CMAKE_CURRENT_BINARY_DIR}/fuzz_corpus/fuzz_seeds)
    set_tests_properties(ccamr_fuzz_smoke PROPERTIES TIMEOUT 120 LABELS fuzz)

    # Opt-in bounded long-run campaign. Still deterministic in its seed and
    # bounded in wall-clock and memory; it writes new units only under the
    # build tree, never the source tree.
    if(CCAMR_FUZZ_LONG)
      file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/tests/conformance/fuzz_seeds
        DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/fuzz_long_corpus)
      add_test(NAME ccamr_fuzz_long
        COMMAND ccamr_fuzz_compile
          -max_total_time=${CCAMR_FUZZ_LONG_SECONDS}
          -seed=1729
          -max_len=8192
          -timeout=10
          -rss_limit_mb=2048
          -print_final_stats=1
          ${CMAKE_CURRENT_BINARY_DIR}/fuzz_long_corpus/fuzz_seeds)
      math(EXPR CCAMR_FUZZ_LONG_TIMEOUT "${CCAMR_FUZZ_LONG_SECONDS} + 120")
      set_tests_properties(ccamr_fuzz_long PROPERTIES
        TIMEOUT ${CCAMR_FUZZ_LONG_TIMEOUT} LABELS fuzz)
    endif()
  endif()
endif()

# ---------------------------------------------------------------------------
# Tests. CMake owns all test wiring; workers only add tests/<area>_test.cpp.
# ---------------------------------------------------------------------------
if(BUILD_TESTING)
  add_executable(ccamr_tests tests/tests.cpp tests/other.cpp)
  target_link_libraries(ccamr_tests PRIVATE Headstone::CCAMR)
  ccamr_quality_flags(ccamr_tests)
  add_test(NAME ccamr_tests COMMAND ccamr_tests)

  # Dedicated multi-translation-unit ODR/symbol-clash check.
  set(CCAMR_ODR_MAIN ${CCAMR_HEADER_CHECK_DIR}/odr_main.cpp)
  file(WRITE ${CCAMR_ODR_MAIN}
    "#include <ccamr/ccamr.hpp>\nint other_translation_unit();\nint main() { return other_translation_unit(); }\n")
  add_executable(ccamr_odr_test ${CCAMR_ODR_MAIN} tests/other.cpp)
  target_link_libraries(ccamr_odr_test PRIVATE Headstone::CCAMR)
  ccamr_quality_flags(ccamr_odr_test)
  add_test(NAME ccamr_odr COMMAND ccamr_odr_test)

  file(GLOB CCAMR_TEST_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/*_test.cpp)
  foreach(test_source IN LISTS CCAMR_TEST_SOURCES)
    get_filename_component(test_name ${test_source} NAME_WE)
    add_executable(ccamr_${test_name} ${test_source})
    if(test_name STREQUAL "integration_test")
      # Second translation unit: proves the umbrella header is ODR-safe.
      target_sources(ccamr_${test_name} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration_second_tu.cpp)
    endif()
    target_link_libraries(ccamr_${test_name} PRIVATE Headstone::CCAMR)
    ccamr_quality_flags(ccamr_${test_name})
    add_test(NAME ${test_name} COMMAND ccamr_${test_name})
    if(test_name STREQUAL "backend_test")
      # Reads the checked-in opcode sources by relative path.
      set_tests_properties(${test_name} PROPERTIES
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
    endif()
  endforeach()

  # Install-tree consumer smoke test: install this build, then configure,
  # build an external project against Headstone::CCAMR only, then exercise the
  # installed runtime without external commands on PATH.
  add_test(NAME ccamr_install_consumer
    COMMAND ${CMAKE_COMMAND}
      -DCCAMR_BUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}
      -DCCAMR_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
      -DCCAMR_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/consumer-prefix
      -DCCAMR_CONSUMER_BUILD=${CMAKE_CURRENT_BINARY_DIR}/consumer-build
      -DCCAMR_CXX_COMPILER=${CMAKE_CXX_COMPILER}
      -DCCAMR_BUILD_TYPE=${CMAKE_BUILD_TYPE}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/consumer_smoke.cmake)
  set_tests_properties(ccamr_install_consumer PROPERTIES TIMEOUT 180)

  # Differential Lua 5.4 conformance runs in the default gate. The runner
  # auto-detects a reference interpreter (env LUA54, then PATH) and exits 77
  # with an explicit SKIP message when none exists, so an absent reference is
  # never silently reported as a pass.
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME ccamr_imported_errors
      COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/conformance/imported_errors.py
        $<TARGET_FILE:ccamr_conformance_driver>)
    set_tests_properties(ccamr_imported_errors PROPERTIES
      TIMEOUT 60 SKIP_RETURN_CODE 77 LABELS conformance)
    add_test(NAME ccamr_conformance
      COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/conformance/run_conformance.py
        --ccamr $<TARGET_FILE:ccamr_conformance_driver>
        --corpus ${CMAKE_CURRENT_SOURCE_DIR}/tests/conformance/corpus)
    set_tests_properties(ccamr_conformance PROPERTIES
      TIMEOUT 180 SKIP_RETURN_CODE 77 LABELS conformance)

    # Optional hook for a legally obtained upstream Lua 5.4 test suite. The
    # suite is never vendored; CCAMR_LUA_TESTS_DIR points at the user's copy.
    if(CCAMR_LUA_TESTS_DIR)
      add_test(NAME ccamr_lua_upstream
        COMMAND ${Python3_EXECUTABLE}
          ${CMAKE_CURRENT_SOURCE_DIR}/tests/conformance/run_conformance.py
          --ccamr $<TARGET_FILE:ccamr_conformance_driver>
          --upstream ${CCAMR_LUA_TESTS_DIR}
          --manifest ${CCAMR_LUA_TESTS_MANIFEST})
      set_tests_properties(ccamr_lua_upstream PROPERTIES
        TIMEOUT 600 SKIP_RETURN_CODE 77 LABELS conformance)
    endif()
  else()
    message(STATUS "Python3 not found: differential conformance CTest is not registered")
  endif()

  # Proves the sanitizer instrumentation is actually active in this build, so
  # `CCAMR_SANITIZE=address,...` cannot quietly produce an uninstrumented gate.
  if(CCAMR_SANITIZE MATCHES "address")
    add_executable(ccamr_sanitizer_check tools/sanitizer_check.cpp)
    target_link_libraries(ccamr_sanitizer_check PRIVATE Headstone::CCAMR)
    ccamr_quality_flags(ccamr_sanitizer_check)
    add_test(NAME ccamr_sanitizer_presence COMMAND ccamr_sanitizer_check)
    set_tests_properties(ccamr_sanitizer_presence PROPERTIES LABELS sanitizer)
  endif()
endif()

# ---------------------------------------------------------------------------
# Amalgam8 opcode regeneration check (development only, unchanged contract).
# ---------------------------------------------------------------------------
set(CCAMR_AMALGAM8_EXECUTABLE "" CACHE FILEPATH "Path to the Amalgam8 executable")
if(CCAMR_AMALGAM8_EXECUTABLE)
  add_custom_target(ccamr_verify_opcodes
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/amalgam8
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/amalgam8/Opcodes.am8 ${CMAKE_CURRENT_BINARY_DIR}/amalgam8/Opcodes.am8
    COMMAND ${CCAMR_AMALGAM8_EXECUTABLE} --api ${CMAKE_CURRENT_BINARY_DIR}/amalgam8/Opcodes.am8
    COMMAND ${CMAKE_COMMAND} -E compare_files ${CMAKE_CURRENT_BINARY_DIR}/amalgam8/Opcodes.hpp ${CMAKE_CURRENT_SOURCE_DIR}/include/ccamr/generated_opcodes.hpp
    COMMENT "Verifying Amalgam8-generated opcode vocabulary" VERBATIM)
endif()

# ---------------------------------------------------------------------------
# Embedding ABI fixtures: the pure-C11 value-transport test and the
# two-translation-unit ODR/C-ABI test. `tests/*_test.cpp` globbing cannot
# express either shape, so the fixture file owns those two targets. A C
# compiler is only needed for the development test gate; configure emits an
# explicit message and skips the fixtures when none is available (the installed
# consumer interface stays C++17-only either way). Only the top-level project
# enables the C language, so `add_subdirectory(CCAMR)` never changes a parent's
# language/toolchain set.
# ---------------------------------------------------------------------------
if(BUILD_TESTING AND CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  include(CheckLanguage)
  check_language(C)
  if(CMAKE_C_COMPILER)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_abi.cmake)
    # `ccamr_embed_c` links sanitized C++ shim objects but the fixture applies
    # the sanitizer flags to that OBJECT library, whose link options do not
    # propagate. Apply them to the final executable as well, so an enabled
    # sanitizer gate is never half-instrumented at link time.
    if(CCAMR_SANITIZE AND TARGET ccamr_embed_c)
      target_compile_options(ccamr_embed_c PRIVATE
        -fsanitize=${CCAMR_SANITIZE} -fno-omit-frame-pointer)
      target_link_options(ccamr_embed_c PRIVATE -fsanitize=${CCAMR_SANITIZE})
    endif()
  else()
    message(STATUS "No C compiler found: embed_c/embed_two_unit fixtures not registered")
  endif()
endif()
