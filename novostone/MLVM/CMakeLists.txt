cmake_minimum_required(VERSION 3.20)
project(MLVM LANGUAGES C)

include(CTest)
include(GNUInstallDirs)

add_library(mlvm INTERFACE)
add_library(MLVM::mlvm ALIAS mlvm)
target_compile_features(mlvm INTERFACE c_std_11)
target_include_directories(mlvm INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

install(TARGETS mlvm EXPORT MLVMTargets)
install(FILES kernel.h catalog.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM)
install(DIRECTORY analyzer concurrency extcc ffi generator interop interp
  intrinsics ir memory optimization polyhedral runtime support transformer validator
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM
  FILES_MATCHING PATTERN "*.h")
install(EXPORT MLVMTargets NAMESPACE MLVM::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/MLVM)

if(BUILD_TESTING)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(MLVM_ISL QUIET IMPORTED_TARGET isl)
  endif()
  file(GLOB_RECURSE mlvm_tests CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.c")
  foreach(source IN LISTS mlvm_tests)
    file(RELATIVE_PATH test_name "${CMAKE_CURRENT_SOURCE_DIR}/tests" "${source}")
    if(test_name MATCHES "^polyhedral/" AND NOT MLVM_ISL_FOUND)
      message(STATUS "Skipping ${test_name}: isl not found")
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
    if(is_polyhedral)
      target_link_libraries("mlvm_test_${test_name}" PRIVATE PkgConfig::MLVM_ISL)
    endif()
    add_test(NAME "mlvm_${test_name}" COMMAND "mlvm_test_${test_name}")
  endforeach()
endif()
