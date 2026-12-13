cmake_minimum_required(VERSION 3.20)
project(openaipp VERSION 0.2.0 LANGUAGES CXX)

set(_openaipp_top_level OFF)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(_openaipp_top_level ON)
endif()
option(OPENAIPP_ENABLE_OPENSSL "Enable HTTPS via OpenSSL" ON)
option(OPENAIPP_ENABLE_DSL "Enable DSLtk adapters" ON)
option(OPENAIPP_BUILD_TESTS "Build offline tests" ${_openaipp_top_level})
option(OPENAIPP_BUILD_SMOKE "Build the multi-TU smoke test (legacy option)" OFF)
option(OPENAIPP_BUILD_EXAMPLES "Build examples" OFF)
option(OPENAIPP_BUILD_DOCS "Build the documentation and manual" OFF)
option(OPENAIPP_SANITIZE "Enable address and undefined behavior sanitizers in tests" OFF)

include(GNUInstallDirs)
add_library(openaipp INTERFACE)
add_library(openaipp::openaipp ALIAS openaipp)
target_compile_features(openaipp INTERFACE cxx_std_20)
target_include_directories(openaipp INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_include_directories(openaipp SYSTEM INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/cpp-httplib>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/nlohmann-json/single_include>)

if(OPENAIPP_ENABLE_DSL)
  target_include_directories(openaipp SYSTEM INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party>)
endif()

set(OPENAIPP_WITH_OPENSSL OFF)
if(OPENAIPP_ENABLE_OPENSSL)
  find_package(OpenSSL QUIET)
  if(OpenSSL_FOUND)
    set(OPENAIPP_WITH_OPENSSL ON)
    target_compile_definitions(openaipp INTERFACE CPPHTTPLIB_OPENSSL_SUPPORT)
    target_link_libraries(openaipp INTERFACE OpenSSL::SSL OpenSSL::Crypto)
  else()
    message(WARNING "OpenSSL not found; HTTPS is disabled")
  endif()
endif()
target_compile_definitions(openaipp INTERFACE
  OPENAIPP_HAS_OPENSSL=$<BOOL:${OPENAIPP_WITH_OPENSSL}>
  OPENAIPP_HAS_DSL=$<BOOL:${OPENAIPP_ENABLE_DSL}>)

if(OPENAIPP_BUILD_TESTS OR OPENAIPP_BUILD_SMOKE)
  enable_testing()
  add_subdirectory(tests)
endif()
if(OPENAIPP_BUILD_EXAMPLES)
  add_executable(openaipp_responses examples/responses.cpp)
  target_link_libraries(openaipp_responses PRIVATE openaipp)
endif()
if(OPENAIPP_BUILD_DOCS)
  add_subdirectory(docs)
endif()

install(TARGETS openaipp EXPORT openaippTargets)
if(OPENAIPP_ENABLE_DSL)
  install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(FILES third_party/MetaTk/DSLtk/DSLtk.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MetaTk/DSLtk)
else()
  install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} PATTERN "DSL" EXCLUDE)
endif()
install(FILES third_party/cpp-httplib/httplib.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY third_party/nlohmann-json/single_include/nlohmann
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

set(_package_dir ${CMAKE_INSTALL_LIBDIR}/cmake/openaipp)
install(EXPORT openaippTargets NAMESPACE openaipp:: DESTINATION ${_package_dir})
include(CMakePackageConfigHelpers)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/openaippConfigVersion.cmake
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
configure_package_config_file(cmake/openaippConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/openaippConfig.cmake INSTALL_DESTINATION ${_package_dir})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/openaippConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/openaippConfigVersion.cmake DESTINATION ${_package_dir})
