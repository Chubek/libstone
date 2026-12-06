cmake_minimum_required(VERSION 3.20)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  project(TraceMLSDK VERSION 1.0.0 LANGUAGES C CXX)
endif()

include("../../../cmake/LibstoneBuild.cmake")
option(TRACEML_SDK_BUILD_TESTS "Build TraceML SDK tests" "${LIBSTONE_BUILD_TESTS}")

# Added after Tourchstone by the libstone root; enable just the needed
# Tourchstone components if building the SDK standalone or with it disabled.
if(NOT TARGET Tourchstone::dynload AND NOT TARGET Tourchstone::dyninvoke)
  function(traceml_sdk_add_tourchstone)
    set(TOURCHSTONE_BUILD_DYNLOAD ON)
    set(TOURCHSTONE_BUILD_DYNINVOKE ON)
    set(TOURCHSTONE_BUILD_XBIND OFF)
    set(DYNLOAD_BUILD_TOOLS OFF)
    set(DYNLOAD_BUILD_TESTS OFF)
    set(DYNINVOKE_BUILD_TOOLS OFF)
    set(DYNINVOKE_BUILD_TESTS OFF)
    add_subdirectory("../../../tourchstone" "${CMAKE_CURRENT_BINARY_DIR}/tourchstone")
  endfunction()
  traceml_sdk_add_tourchstone()
endif()
if(NOT TARGET Tourchstone::dynload OR NOT TARGET Tourchstone::dyninvoke)
  message(FATAL_ERROR "TraceML SDK needs both Tourchstone::dynload and Tourchstone::dyninvoke")
endif()

add_library(traceml_sdk_plugin INTERFACE)
add_library(TraceMLSDK::plugin ALIAS traceml_sdk_plugin)
set_target_properties(traceml_sdk_plugin PROPERTIES EXPORT_NAME plugin)
target_include_directories(traceml_sdk_plugin INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

add_library(traceml_sdk_host STATIC src/host.cpp)
add_library(TraceMLSDK::host ALIAS traceml_sdk_host)
set_target_properties(traceml_sdk_host PROPERTIES EXPORT_NAME host
  POSITION_INDEPENDENT_CODE ON)
target_compile_features(traceml_sdk_host PUBLIC cxx_std_20)
target_link_libraries(traceml_sdk_host PUBLIC traceml_sdk_plugin
  PRIVATE Tourchstone::dynload Tourchstone::dyninvoke)
libstone_warnings(traceml_sdk_host)

add_executable(traceml-sdk src/main.cpp)
target_link_libraries(traceml-sdk PRIVATE traceml_sdk_host)
libstone_warnings(traceml-sdk)
if(BUILD_SHARED_LIBS AND UNIX AND NOT DEFINED CMAKE_INSTALL_RPATH)
  file(RELATIVE_PATH _sdk_lib_from_bin "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
  if(APPLE)
    set_target_properties(traceml-sdk PROPERTIES INSTALL_RPATH "@loader_path/${_sdk_lib_from_bin}")
  else()
    set_target_properties(traceml-sdk PROPERTIES INSTALL_RPATH "$ORIGIN/${_sdk_lib_from_bin}")
  endif()
endif()

install(TARGETS traceml_sdk_host traceml_sdk_plugin EXPORT TraceMLSDKTargets
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(TARGETS traceml-sdk RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(EXPORT TraceMLSDKTargets NAMESPACE TraceMLSDK::
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/TraceMLSDK")
install(FILES TraceMLSDKConfig.cmake DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/TraceMLSDK")

if(TRACEML_SDK_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

option(TRACEML_SDK_BUILD_GMACHINE "Build the G-machine SDK example plugin" ON)
if(TRACEML_SDK_BUILD_GMACHINE)
  add_subdirectory(plugins/gmachine)
endif()
option(TRACEML_SDK_BUILD_CCAMR_MACHINE "Build the CCAMR-defined machine SDK plugin" OFF)
if(TRACEML_SDK_BUILD_CCAMR_MACHINE)
  add_subdirectory(plugins/ccamr)
endif()
