cmake_minimum_required(VERSION 3.20)
project(MLVM LANGUAGES C CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  include(CTest)
endif()
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(MLVM_WITH_ISL "Enable native polyhedral kernel execution when ISL is available" ON)
if(MLVM_WITH_ISL)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(MLVM_ISL QUIET IMPORTED_TARGET isl)
  endif()
endif()

add_library(mlvm INTERFACE)
add_library(MLVM::mlvm ALIAS mlvm)
target_compile_features(mlvm INTERFACE c_std_11)
target_include_directories(mlvm INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

add_library(mlvm_bekern STATIC
  bekern/bekern.cpp
  bekern/architecture.cpp
  bekern/binary_formats.cpp
  bekern/codegen.cpp
  bekern/isel.cpp
  bekern/layout.cpp
  bekern/peephole.cpp
  bekern/regalloc.cpp
  bekern/schedule.cpp)
add_library(MLVM::bekern ALIAS mlvm_bekern)
set_target_properties(mlvm_bekern PROPERTIES EXPORT_NAME bekern
  CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)
target_compile_features(mlvm_bekern PRIVATE cxx_std_20)
target_link_libraries(mlvm_bekern PUBLIC MLVM::mlvm)

add_library(mlvm_ilkern STATIC
  ilkern/ilkern.cpp
  ilkern/core.cpp
  ilkern/analysis.cpp
  ilkern/optimization.cpp
  ilkern/lowering.cpp
  ilkern/compute.cpp
  ilkern/dialects.cpp
  ilkern/frontend.cpp
  ilkern/lua.cpp)
add_library(MLVM::ilkern ALIAS mlvm_ilkern)
set_target_properties(mlvm_ilkern PROPERTIES EXPORT_NAME ilkern
  CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)
target_compile_features(mlvm_ilkern PRIVATE cxx_std_20)
target_link_libraries(mlvm_ilkern PUBLIC MLVM::mlvm PRIVATE MLVM::bekern)
set(mlvm_enable_isl OFF)
if(MLVM_WITH_ISL AND MLVM_ISL_FOUND)
  set(mlvm_enable_isl ON)
  target_sources(mlvm_ilkern PRIVATE ilkern/isl.cpp)
  target_link_libraries(mlvm_ilkern PRIVATE PkgConfig::MLVM_ISL)
  target_compile_definitions(mlvm_ilkern PRIVATE MLVM_HAVE_ISL)
endif()

install(TARGETS mlvm mlvm_bekern mlvm_ilkern EXPORT MLVMTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES kernel.h catalog.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM)
install(FILES ilkern/ilkern.h ilkern/modules.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/ilkern)
install(FILES bekern/bekern.h bekern/modules.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/bekern)
install(DIRECTORY analyzer concurrency extcc ffi generator interop interp
  intrinsics ir memory optimization polyhedral runtime support transformer validator
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM
  FILES_MATCHING PATTERN "*.h")
install(EXPORT MLVMTargets NAMESPACE MLVM::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/MLVM)
configure_package_config_file(cmake/MLVMConfig.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/MLVMConfig.cmake"
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/MLVM)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/MLVMConfig.cmake"
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/MLVM)

if((CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND BUILD_TESTING) OR NOVOSTONE_BUILD_TESTS)
  file(GLOB_RECURSE mlvm_tests CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.c")
  foreach(source IN LISTS mlvm_tests)
    file(RELATIVE_PATH test_name "${CMAKE_CURRENT_SOURCE_DIR}/tests" "${source}")
    if(test_name MATCHES "^polyhedral/" AND NOT mlvm_enable_isl)
      message(STATUS "Skipping ${test_name}: ISL support is unavailable or disabled")
      continue()
    endif()
    set(is_polyhedral FALSE)
    if(test_name MATCHES "^polyhedral/")
      set(is_polyhedral TRUE)
    endif()
    string(REPLACE "/" "_" test_name "${test_name}")
    string(REGEX REPLACE "\\.c$" "" test_name "${test_name}")
    add_executable("mlvm_test_${test_name}" "${source}")
    target_link_libraries("mlvm_test_${test_name}" PRIVATE MLVM::mlvm)
    # These C tests use assert() for setup as well as result checks.
    if(MSVC)
      target_compile_options("mlvm_test_${test_name}" PRIVATE /UNDEBUG)
    else()
      target_compile_options("mlvm_test_${test_name}" PRIVATE -UNDEBUG)
    endif()
    if(is_polyhedral)
      target_link_libraries("mlvm_test_${test_name}" PRIVATE PkgConfig::MLVM_ISL)
    endif()
    add_test(NAME "mlvm_${test_name}" COMMAND "mlvm_test_${test_name}")
  endforeach()
  add_executable(mlvm_test_ilkern tests/ilkern_test.cpp)
  target_compile_features(mlvm_test_ilkern PRIVATE cxx_std_20)
  target_link_libraries(mlvm_test_ilkern PRIVATE MLVM::ilkern)
  if(mlvm_enable_isl)
    target_compile_definitions(mlvm_test_ilkern PRIVATE MLVM_HAVE_ISL)
  endif()
  add_test(NAME mlvm_ilkern COMMAND mlvm_test_ilkern)

  add_executable(mlvm_test_bekern tests/bekern_test.cpp)
  target_compile_features(mlvm_test_bekern PRIVATE cxx_std_20)
  target_link_libraries(mlvm_test_bekern PRIVATE MLVM::bekern)
  add_test(NAME mlvm_bekern COMMAND mlvm_test_bekern)
endif()
