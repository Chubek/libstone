cmake_minimum_required(VERSION 3.20)
project(Lazuli VERSION 0.1.0 LANGUAGES C CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(LAZULI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(LAZULI_SDK_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/SDK/include/lazuli/sdk.hpp")
option(LAZULI_BUILD_TOOLS "Build Amalgam8 generator and Ruby CLI" OFF)
option(LAZULI_BUILD_ILAZULI "Build the standalone REPLGen Lazuli console" OFF)
option(LAZULI_BUILD_TESTS "Build Lazuli tests" OFF)
option(LAZULI_BUILD_NATIVE "Enable linked MLVM native CLI" OFF)
set(LAZULI_MLVM_LIBS "" CACHE STRING "MLVM ILKERN and BEKERN libraries/targets")

# Header-only VM target; the optional REPLGen/MLVM headers have their own
# dependencies and are never pulled into lazuli.hpp.
add_library(lazuli INTERFACE)
add_library(Headstone::Lazuli ALIAS lazuli)
set_target_properties(lazuli PROPERTIES EXPORT_NAME Lazuli)
target_compile_features(lazuli INTERFACE cxx_std_20)
target_include_directories(lazuli INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/SDK/include>
  $<BUILD_INTERFACE:${LAZULI_ROOT}/firestone/libbignum>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/lazuli/deps>)

install(TARGETS lazuli EXPORT LazuliTargets)
install(DIRECTORY include/lazuli DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES "${LAZULI_SDK_HEADER}" DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/lazuli)
install(FILES "${LAZULI_ROOT}/firestone/libbignum/BigInt.hpp"
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/lazuli/deps)
install(EXPORT LazuliTargets NAMESPACE Headstone:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Lazuli)
configure_package_config_file(cmake/LazuliConfig.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/LazuliConfig.cmake"
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Lazuli)
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/LazuliConfigVersion.cmake"
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/LazuliConfig.cmake"
              "${CMAKE_CURRENT_BINARY_DIR}/LazuliConfigVersion.cmake"
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Lazuli)

if(LAZULI_BUILD_NATIVE AND NOT LAZULI_BUILD_TOOLS)
  message(FATAL_ERROR "LAZULI_BUILD_NATIVE requires LAZULI_BUILD_TOOLS")
endif()
if(LAZULI_BUILD_TOOLS)
  if(NOT UNIX)
    message(FATAL_ERROR "Lazuli REPL CLI currently requires POSIX")
  endif()
  find_package(Threads REQUIRED)
  add_executable(lazuli_am8 tools/amalgam8_lazuli.cpp)
  target_compile_features(lazuli_am8 PRIVATE cxx_std_20)
  target_include_directories(lazuli_am8 PRIVATE
    "${LAZULI_ROOT}/cornerstone/Amalgam8"
    "${LAZULI_ROOT}/firestone/libdsl")
  set(gendir "${CMAKE_CURRENT_BINARY_DIR}/generated")
  add_custom_command(OUTPUT "${gendir}/LazuliCLI.cpp"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${gendir}"
    COMMAND lazuli_am8 cli "${CMAKE_CURRENT_SOURCE_DIR}/amalgam8/LazuliCLI.am8" "${gendir}/LazuliCLI.cpp"
    DEPENDS lazuli_am8 amalgam8/LazuliCLI.am8 VERBATIM)
  add_executable(lazuli_cli "${gendir}/LazuliCLI.cpp")
  set_target_properties(lazuli_cli PROPERTIES OUTPUT_NAME lazuli)
  target_link_libraries(lazuli_cli PRIVATE Headstone::Lazuli Threads::Threads ${CMAKE_DL_LIBS})
  target_include_directories(lazuli_cli PRIVATE
    "${LAZULI_ROOT}/cornerstone/Amalgam8/REPLGen/include"
    "${LAZULI_ROOT}/leadstone/TTyPack/include"
    "${LAZULI_ROOT}/leadstone/ZethaDB/include")
  if(LAZULI_BUILD_NATIVE)
    if(NOT LAZULI_MLVM_LIBS)
      message(FATAL_ERROR "Supply LAZULI_MLVM_LIBS with MLVM ILKERN;BEKERN archives/targets")
    endif()
    target_compile_definitions(lazuli_cli PRIVATE LAZULI_WITH_MLVM)
    target_include_directories(lazuli_cli PRIVATE "${LAZULI_ROOT}/novostone")
    target_link_libraries(lazuli_cli PRIVATE ${LAZULI_MLVM_LIBS})
  endif()
  file(GLOB runtime_headers CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/include/lazuli/*")
  add_custom_command(OUTPUT "${gendir}/Lazuli.hpp"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${gendir}"
    COMMAND lazuli_am8 amalgamate "${LAZULI_SDK_HEADER}"
            "${gendir}/Lazuli.hpp" "${CMAKE_CURRENT_SOURCE_DIR}/include" "${LAZULI_ROOT}/firestone/libbignum"
    DEPENDS lazuli_am8 "${LAZULI_SDK_HEADER}" ${runtime_headers} "${LAZULI_ROOT}/firestone/libbignum/BigInt.hpp" VERBATIM)
  add_custom_target(lazuli_dist ALL DEPENDS "${gendir}/Lazuli.hpp")
  install(TARGETS lazuli_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES "${gendir}/Lazuli.hpp" DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
endif()
if(LAZULI_BUILD_TESTS)
  enable_testing()
  foreach(name IN ITEMS value frontend vm core stdlib stdlib_vm services stdlib_extra host_io directives)
    add_executable(lazuli_${name}_test tests/${name}.cpp)
    target_link_libraries(lazuli_${name}_test PRIVATE Headstone::Lazuli)
    add_test(NAME lazuli.${name} COMMAND lazuli_${name}_test)
  endforeach()
  add_executable(lazuli_c_embed_test tests/c_embed.c tests/c_embed_bridge.cxx)
  target_link_libraries(lazuli_c_embed_test PRIVATE Headstone::Lazuli)
  add_test(NAME lazuli.c_embed COMMAND lazuli_c_embed_test)
  add_executable(lazuli_sdk_example SDK/examples/host_extension.cpp)
  target_link_libraries(lazuli_sdk_example PRIVATE Headstone::Lazuli)
  add_test(NAME lazuli.sdk COMMAND lazuli_sdk_example)
  if(LAZULI_BUILD_TOOLS)
    add_executable(lazuli_sdk_amalgamated_example SDK/examples/host_extension.cpp)
    add_dependencies(lazuli_sdk_amalgamated_example lazuli_dist)
    target_compile_features(lazuli_sdk_amalgamated_example PRIVATE cxx_std_20)
    target_compile_definitions(lazuli_sdk_amalgamated_example PRIVATE LAZULI_SDK_AMALGAMATED)
    target_include_directories(lazuli_sdk_amalgamated_example PRIVATE "${gendir}")
    add_test(NAME lazuli.sdk_amalgamated COMMAND lazuli_sdk_amalgamated_example)
  endif()
endif()
if(LAZULI_BUILD_ILAZULI)
  if(NOT UNIX)
    message(FATAL_ERROR "ilazuli requires POSIX")
  endif()
  add_subdirectory(repl)
endif()
