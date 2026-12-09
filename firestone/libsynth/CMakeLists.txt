# LibSynth is a set of independent C++20 headers. Firestone::synth exposes the
# include paths; candidate types, semantics, costs, identity, transport and
# rendering remain caller-owned.
add_library(firestone_synth INTERFACE)
add_library(Firestone::synth ALIAS firestone_synth)
set_target_properties(firestone_synth PROPERTIES EXPORT_NAME synth)
target_compile_features(firestone_synth INTERFACE cxx_std_20)
target_include_directories(firestone_synth INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/firestone/libsynth>)

# The optional in-process transport includes <smtlib2/...> headers. Bootstrap
# only that interface dependency in focused builds; no process, solver, logic
# or script is selected here. Function scope keeps bootstrap settings local.
function(_firestone_synth_bootstrap_smtlib2)
  if(TARGET Headstone::SMTLIB2)
    return()
  endif()
  if(NOT LIBSTONE_SOURCE_DIR OR
     NOT EXISTS "${LIBSTONE_SOURCE_DIR}/headstone/SMTLIB2/CMakeLists.txt")
    message(FATAL_ERROR "LibSynth needs the Headstone SMTLIB2 source tree for its optional transport")
  endif()
  set(BUILD_TESTING OFF)
  set(SMTLIB2_BUILD_EXAMPLES OFF)
  add_subdirectory("${LIBSTONE_SOURCE_DIR}/headstone/SMTLIB2"
                   "${CMAKE_CURRENT_BINARY_DIR}/headstone/SMTLIB2")
endfunction()
_firestone_synth_bootstrap_smtlib2()
target_link_libraries(firestone_synth INTERFACE Headstone::SMTLIB2)

install(TARGETS firestone_synth EXPORT FirestoneTargets)

file(GLOB _firestone_synth_headers CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp")
list(SORT _firestone_synth_headers)
if(NOT _firestone_synth_headers)
  message(FATAL_ERROR "No LibSynth headers found in ${CMAKE_CURRENT_SOURCE_DIR}")
endif()
install(FILES ${_firestone_synth_headers}
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/firestone/libsynth")

# One generated translation unit and one object-library target per header:
# a header must compile alone with the same C++20 and warning contract as tests.
set(_firestone_synth_header_targets)
foreach(_header IN LISTS _firestone_synth_headers)
  get_filename_component(_header_name "${_header}" NAME)
  get_filename_component(_header_stem "${_header}" NAME_WE)
  string(MAKE_C_IDENTIFIER "${_header_stem}" _header_id)
  set(_header_target "firestone_synth_header_${_header_id}")
  set(_header_source
    "${CMAKE_CURRENT_BINARY_DIR}/standalone_headers/${_header_id}.cpp")
  file(GENERATE OUTPUT "${_header_source}"
    CONTENT "#include \"${_header_name}\"\n")
  set_source_files_properties("${_header_source}" PROPERTIES GENERATED TRUE)
  add_library("${_header_target}" OBJECT "${_header_source}")
  target_link_libraries("${_header_target}" PRIVATE Firestone::synth)
  set_target_properties("${_header_target}" PROPERTIES
    CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options("${_header_target}" PRIVATE
      -Wall -Wextra -Wpedantic -Werror)
  endif()
  list(APPEND _firestone_synth_header_targets "${_header_target}")
endforeach()
add_custom_target(firestone_synth_standalone_headers ALL)
add_dependencies(firestone_synth_standalone_headers
  ${_firestone_synth_header_targets})

set(_firestone_synth_contract_args
  "-DLIBSYNTH_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}")
if(LIBSTONE_SOURCE_DIR)
  list(APPEND _firestone_synth_contract_args
    "-DLIBSTONE_SOURCE_DIR=${LIBSTONE_SOURCE_DIR}")
endif()
add_test(NAME firestone.synth.header_contract
  COMMAND "${CMAKE_COMMAND}"
    ${_firestone_synth_contract_args}
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/header_contract.cmake")
set_tests_properties(firestone.synth.header_contract PROPERTIES TIMEOUT 20)

if(FIRESTONE_BUILD_SYNTH_TESTS)
  file(GLOB _firestone_synth_suites CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
  list(SORT _firestone_synth_suites)
  foreach(_source IN LISTS _firestone_synth_suites)
    get_filename_component(_suite "${_source}" NAME_WE)
    set(_target "firestone_synth_${_suite}_test")
    add_executable("${_target}" "${_source}")
    target_link_libraries("${_target}" PRIVATE Firestone::synth)
    set_target_properties("${_target}" PROPERTIES
      CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
      target_compile_options("${_target}" PRIVATE
        -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME "firestone.synth.${_suite}" COMMAND "${_target}")
    set_tests_properties("firestone.synth.${_suite}" PROPERTIES TIMEOUT 20)
  endforeach()
endif()
