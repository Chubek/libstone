add_library(firestone_synth INTERFACE)
add_library(Firestone::synth ALIAS firestone_synth)
set_target_properties(firestone_synth PROPERTIES EXPORT_NAME synth)
target_compile_features(firestone_synth INTERFACE cxx_std_20)
target_include_directories(firestone_synth INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/firestone/libsynth>)

# LibSynth's default solver is the in-tree header-only Headstone SMTLIB2.
# Bootstrap only that subdirectory in focused builds so a Firestone-only
# configuration does not need to enable the whole Headstone aggregate.
if(NOT TARGET Headstone::SMTLIB2)
  set(_firestone_synth_saved_build_testing "${BUILD_TESTING}")
  set(BUILD_TESTING OFF)
  set(SMTLIB2_BUILD_EXAMPLES OFF)
  add_subdirectory("${LIBSTONE_SOURCE_DIR}/headstone/SMTLIB2"
                   "${CMAKE_CURRENT_BINARY_DIR}/headstone/SMTLIB2")
  set(BUILD_TESTING "${_firestone_synth_saved_build_testing}")
  unset(SMTLIB2_BUILD_EXAMPLES)
  unset(_firestone_synth_saved_build_testing)
endif()
target_link_libraries(firestone_synth INTERFACE Headstone::SMTLIB2)

install(TARGETS firestone_synth EXPORT FirestoneTargets)
install(DIRECTORY ./ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/firestone/libsynth
  FILES_MATCHING PATTERN "*.hpp" PATTERN "tests" EXCLUDE)

if(FIRESTONE_BUILD_SYNTH_TESTS)
  file(GLOB suites CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
  foreach(source IN LISTS suites)
    get_filename_component(suite "${source}" NAME_WE)
    set(target firestone_synth_${suite}_test)
    add_executable(${target} "${source}")
    target_link_libraries(${target} PRIVATE Firestone::synth)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
      target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME firestone.synth.${suite} COMMAND ${target})
    set_tests_properties(firestone.synth.${suite} PROPERTIES TIMEOUT 20)
  endforeach()
endif()

option(FIRESTONE_BUILD_SYNTH_BENCHMARK "Build the LibSynth search benchmark" OFF)
if(FIRESTONE_BUILD_SYNTH_BENCHMARK)
  add_executable(firestone_synth_benchmark examples/search_benchmark.cpp)
  target_link_libraries(firestone_synth_benchmark PRIVATE Firestone::synth)
endif()

option(FIRESTONE_SYNTH_SOLVER_TESTS "Run optional external-solver LibSynth compatibility tests (requires Z3 and cvc5)" OFF)
if(FIRESTONE_SYNTH_SOLVER_TESTS)
  if(NOT FIRESTONE_BUILD_SYNTH_TESTS)
    message(FATAL_ERROR "FIRESTONE_SYNTH_SOLVER_TESTS requires FIRESTONE_BUILD_SYNTH_TESTS")
  endif()
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  find_program(FIRESTONE_SYNTH_Z3 NAMES z3 REQUIRED)
  find_program(FIRESTONE_SYNTH_CVC5 NAMES cvc5 REQUIRED)
  add_executable(firestone_synth_solver_probe examples/solver_probe.cpp)
  target_link_libraries(firestone_synth_solver_probe PRIVATE Firestone::synth)
  set_target_properties(firestone_synth_solver_probe PROPERTIES CXX_EXTENSIONS OFF)
  add_test(NAME firestone.synth.real_solvers COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/solver_integration.py"
    "$<TARGET_FILE:firestone_synth_solver_probe>" "${FIRESTONE_SYNTH_Z3}" "${FIRESTONE_SYNTH_CVC5}")
  set_tests_properties(firestone.synth.real_solvers PROPERTIES TIMEOUT 60)
endif()
