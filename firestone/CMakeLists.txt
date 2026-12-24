cmake_minimum_required(VERSION 3.20)
project(Firestone VERSION 0.1.0 LANGUAGES CXX)

include(../cmake/LibstoneBuild.cmake)
include(CMakePackageConfigHelpers)
option(FIRESTONE_BUILD_TESTS "Build Firestone tests" "${LIBSTONE_BUILD_TESTS}")
option(FIRESTONE_BUILD_DSL_EXAMPLES "Build standalone LibDSL examples" OFF)
option(FIRESTONE_BUILD_MULL "Build the LibDSL MuLL command-line tools" "${LIBSTONE_BUILD_TOOLS}")
option(FIRESTONE_BUILD_SYNTH_TESTS "Build LibSynth tests" "${FIRESTONE_BUILD_TESTS}")
if(FIRESTONE_BUILD_TESTS OR FIRESTONE_BUILD_SYNTH_TESTS)
  enable_testing()
endif()

option(FIRESTONE_ENABLE_OPENMP "Enable OpenMP host compute parallelism" OFF)
find_package(Threads REQUIRED)
if(FIRESTONE_ENABLE_OPENMP)
  find_package(OpenMP REQUIRED COMPONENTS CXX)
endif()

set(firestone_components ir rewrite trs eqsat cps memory object sema diag type vm bignum compute concurrency gfx intrin isel isched regalloc lr front meta)
add_library(firestone INTERFACE)
foreach(component IN LISTS firestone_components)
  add_library(firestone_${component} INTERFACE)
  add_library(Firestone::${component} ALIAS firestone_${component})
  set_target_properties(firestone_${component} PROPERTIES EXPORT_NAME ${component})
  target_compile_features(firestone_${component} INTERFACE cxx_std_17)
  target_include_directories(firestone_${component} INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/firestone>)
endforeach()
add_library(Firestone::firestone ALIAS firestone)
# Simdette requires C++20; keep it separate from the C++17 aggregate.
add_library(firestone_simd INTERFACE)
add_library(Firestone::simd ALIAS firestone_simd)
set_target_properties(firestone_simd PROPERTIES EXPORT_NAME simd)
target_compile_features(firestone_simd INTERFACE cxx_std_20)
target_include_directories(firestone_simd INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../third_party/simdette/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/firestone>)
# LibDSL is independent of the C++17 component aggregate.
add_library(firestone_dsl INTERFACE)
add_library(Firestone::dsl ALIAS firestone_dsl)
set_target_properties(firestone_dsl PROPERTIES EXPORT_NAME dsl)
target_compile_features(firestone_dsl INTERFACE cxx_std_20)
target_include_directories(firestone_dsl INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/libdsl>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/firestone/libdsl>)
add_subdirectory(libsynth)
if(FIRESTONE_BUILD_MULL)
  add_subdirectory(libdsl/mull)
endif()
if(FIRESTONE_BUILD_DSL_EXAMPLES)
  foreach(example IN ITEMS archive_cli archive_dispatch live_lisp)
    add_executable(firestone_dsl_${example} examples/libdsl/${example}.cpp)
    target_link_libraries(firestone_dsl_${example} PRIVATE Firestone::dsl)
    set_target_properties(firestone_dsl_${example} PROPERTIES CXX_EXTENSIONS OFF)
  endforeach()
endif()
target_link_libraries(firestone_isel INTERFACE firestone_ir firestone_rewrite firestone_eqsat)
target_link_libraries(firestone_isched INTERFACE firestone_isel firestone_ir firestone_regalloc)
target_link_libraries(firestone_regalloc INTERFACE firestone_ir)
target_link_libraries(firestone_eqsat INTERFACE firestone_rewrite)
target_link_libraries(firestone_trs INTERFACE firestone_rewrite)
target_link_libraries(firestone_meta INTERFACE firestone_rewrite)
target_link_libraries(firestone_cps INTERFACE firestone_ir)
target_link_libraries(firestone_type INTERFACE firestone_ir firestone_memory)
target_link_libraries(firestone_object INTERFACE firestone_ir firestone_type)
target_link_libraries(firestone_sema INTERFACE firestone_ir)
target_link_libraries(firestone_diag INTERFACE firestone_ir firestone_front firestone_lr)
target_link_libraries(firestone_vm INTERFACE firestone_ir firestone_sema firestone_bignum)
target_link_libraries(firestone_concurrency INTERFACE Threads::Threads)
target_link_libraries(firestone_compute INTERFACE Threads::Threads)
if(FIRESTONE_ENABLE_OPENMP)
  target_link_libraries(firestone_compute INTERFACE OpenMP::OpenMP_CXX)
endif()
foreach(component IN LISTS firestone_components)
  target_link_libraries(firestone INTERFACE firestone_${component})
  list(APPEND firestone_targets firestone_${component})
  list(APPEND firestone_directories lib${component})
  list(APPEND firestone_header_patterns lib${component}/*.hpp)
endforeach()

# Keep the copied single header usable without any Firestone components.
add_library(firestone_native_dsl INTERFACE)
add_library(Firestone::native_dsl ALIAS firestone_native_dsl)
set_target_properties(firestone_native_dsl PROPERTIES EXPORT_NAME native_dsl)
target_link_libraries(firestone_native_dsl INTERFACE firestone_dsl firestone firestone_synth)
target_compile_definitions(firestone_native_dsl INTERFACE LIBDSL_FIRESTONE=1)

install(TARGETS firestone firestone_dsl firestone_native_dsl firestone_simd ${firestone_targets} EXPORT FirestoneTargets)
install(FILES Firestone.hpp FireIR.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/firestone)
install(FILES libdsl/LibDSL.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/firestone/libdsl)
install(DIRECTORY libdsl/mull/native libdsl/mull/stdlib
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/firestone/libdsl/mull
  FILES_MATCHING PATTERN "*.hpp")
install(DIRECTORY ${firestone_directories} DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/firestone FILES_MATCHING PATTERN "*.hpp")
install(DIRECTORY ../third_party/simdette/include/simdette DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/firestone
  FILES_MATCHING PATTERN "*.hpp")
install(FILES ../third_party/simdette/LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/Firestone
  RENAME simdette-LICENSE)
install(EXPORT FirestoneTargets NAMESPACE Firestone:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Firestone)
configure_package_config_file(cmake/FirestoneConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/FirestoneConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Firestone)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/FirestoneConfigVersion.cmake
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/FirestoneConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/FirestoneConfigVersion.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Firestone)

if(FIRESTONE_BUILD_TESTS)
  add_subdirectory(tests/libdsl)
  foreach(suite IN ITEMS checked_operations front front_analysis_regression front_binder front_contract_regression front_control_flow front_graph_regression front_serialization_regression front_transform_regression front_traversal_regression
      ir representations rewrite trs eqsat memory types objects semantics sema_extensions diag cps algorithms extensions vm vm_compiler vm_binary vm_tiering bignum compute concurrency gfx intrin hardening isel isched regalloc meta
      meta_component_regressions meta_directive_ppx_regression meta_expansion_regression meta_quotation_protocol_regression
      lr_automata lr_bottom_up lr_top_down lr_utf8 lr_generators lr_runtimes
      lr_diagnostics lr_diagnostic_recovery)
    add_executable(firestone_${suite}_test tests/${suite}.cpp)
    if(suite MATCHES "^lr_")
      target_link_libraries(firestone_${suite}_test PRIVATE Firestone::lr)
    elseif(suite STREQUAL "diag")
      target_link_libraries(firestone_${suite}_test PRIVATE Firestone::diag)
    elseif(suite MATCHES "^meta($|_)")
      target_link_libraries(firestone_${suite}_test PRIVATE Firestone::meta)
    else()
      target_link_libraries(firestone_${suite}_test PRIVATE Firestone::firestone)
    endif()
    set_target_properties(firestone_${suite}_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
      target_compile_options(firestone_${suite}_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME firestone.${suite} COMMAND firestone_${suite}_test)
    set_tests_properties(firestone.${suite} PROPERTIES TIMEOUT 60)
  endforeach()
  include(tests/LRCodegen.cmake)
  file(GLOB_RECURSE firestone_headers RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS
    ${firestone_header_patterns})
  list(REMOVE_ITEM firestone_headers libcompute/SIMD.hpp)
  list(APPEND firestone_headers Firestone.hpp FireIR.hpp)
  foreach(header IN LISTS firestone_headers)
    string(MAKE_C_IDENTIFIER ${header} header_id)
    set(source ${CMAKE_CURRENT_BINARY_DIR}/headers/${header_id}.cpp)
    file(GENERATE OUTPUT "${source}" CONTENT "#include \"${header}\"\n")
    list(APPEND header_sources ${source})
  endforeach()
  add_library(firestone_header_check OBJECT ${header_sources})
  target_link_libraries(firestone_header_check PRIVATE Firestone::firestone)
  set_target_properties(firestone_header_check PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(firestone_header_check PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  add_executable(firestone_simd_test tests/simd.cpp)
  target_link_libraries(firestone_simd_test PRIVATE Firestone::simd)
  set_target_properties(firestone_simd_test PROPERTIES CXX_EXTENSIONS OFF)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(firestone_simd_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  add_test(NAME firestone.simd COMMAND firestone_simd_test)
  add_test(NAME firestone.install COMMAND ${CMAKE_COMMAND}
    -DFIRESTONE_SOURCE=${CMAKE_CURRENT_SOURCE_DIR} -DFIRESTONE_BINARY=${CMAKE_CURRENT_BINARY_DIR}
    "-DFIRESTONE_CXX_COMPILER=${CMAKE_CXX_COMPILER}" "-DFIRESTONE_CONFIG=$<CONFIG>"
    "-DFIRESTONE_CTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/install.cmake)
endif()
