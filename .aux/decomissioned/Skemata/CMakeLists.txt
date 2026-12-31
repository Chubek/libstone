cmake_minimum_required(VERSION 3.20)
project(Skemata VERSION 0.1.0 LANGUAGES C CXX)

include(../../cmake/LibstoneBuild.cmake)
include(CMakePackageConfigHelpers)

option(SKEMATA_BUILD_TESTS "Build Skemata integration tests" "${LIBSTONE_BUILD_TESTS}")
option(SKEMATA_BUILD_TOOLS "Build the Skemata CLI" "${LIBSTONE_BUILD_TOOLS}")
option(SKEMATA_WITH_SCRIPT_EXTENSIONS "Enable Extens1bl script extensions" ON)
option(SKEMATA_WITH_SIMDETTE "Accelerate the standard UTF-8 codec with Simdette" OFF)
set(SKEMATA_ASDLC_EXECUTABLE "" CACHE FILEPATH "Prebuilt host asdlc")
set(SKEMATA_IR_GENERATOR "" CACHE FILEPATH "Prebuilt host skml-ir-generate")

libstone_aurocks_command(aurocks_command aurocks_dep)

if(SKEMATA_ASDLC_EXECUTABLE)
  if(NOT EXISTS "${SKEMATA_ASDLC_EXECUTABLE}")
    message(FATAL_ERROR "Host asdlc not found: ${SKEMATA_ASDLC_EXECUTABLE}")
  endif()
  set(asdlc_command "${SKEMATA_ASDLC_EXECUTABLE}")
  set(asdlc_dep "${SKEMATA_ASDLC_EXECUTABLE}")
else()
  if(CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "Set SKEMATA_ASDLC_EXECUTABLE to a host asdlc when cross-compiling")
  endif()
  if(NOT TARGET asdlc AND NOT TARGET ASDL::asdlc)
    if(TARGET ASDL::runtime)
      message(FATAL_ERROR "Enable ASDL tools or set SKEMATA_ASDLC_EXECUTABLE")
    endif()
    function(skemata_add_asdl)
      set(ASDL_BUILD_TOOLS ON)
      set(ASDL_BUILD_TESTS OFF)
      set(ASDL_BUILD_MQCTL OFF)
      add_subdirectory("${LIBSTONE_SOURCE_DIR}/cornerstone/ASDL" deps/asdl EXCLUDE_FROM_ALL)
    endfunction()
    skemata_add_asdl()
  endif()
  if(TARGET asdlc)
    set(asdlc_dep asdlc)
  else()
    set(asdlc_dep ASDL::asdlc)
  endif()
  set(asdlc_command "$<TARGET_FILE:${asdlc_dep}>")
endif()

if(NOT TARGET Tourchstone::dynload)
  function(skemata_add_dynload)
    set(BUILD_SHARED_LIBS OFF)
    set(DYNLOAD_BUILD_TOOLS OFF)
    set(DYNLOAD_BUILD_TESTS OFF)
    set(QBFD_BUILD_TESTS OFF)
    add_subdirectory("${LIBSTONE_SOURCE_DIR}/tourchstone/dynload" deps/dynload EXCLUDE_FROM_ALL)
  endfunction()
  skemata_add_dynload()
endif()

if(SKEMATA_WITH_SCRIPT_EXTENSIONS AND NOT TARGET Tourchstone::extens1bl)
  function(skemata_add_extens1bl)
    set(EXTENS1BL_BUILD_TESTS OFF)
    add_subdirectory("${LIBSTONE_SOURCE_DIR}/tourchstone/extens1bl" deps/extens1bl)
  endfunction()
  skemata_add_extens1bl()
endif()

if(SKEMATA_IR_GENERATOR)
  if(NOT EXISTS "${SKEMATA_IR_GENERATOR}")
    message(FATAL_ERROR "Host IR generator not found: ${SKEMATA_IR_GENERATOR}")
  endif()
  set(ir_command "${SKEMATA_IR_GENERATOR}")
  set(ir_dep "${SKEMATA_IR_GENERATOR}")
else()
  if(CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "Set SKEMATA_IR_GENERATOR to a host skml-ir-generate when cross-compiling")
  endif()
  if(NOT TARGET ldynamo)
    function(skemata_add_dynamo)
      set(DYNAMO_BUILD_TESTS OFF)
      set(DYNAMO_BUILD_TOOLS OFF)
      set(BUILD_TESTING OFF)
      add_subdirectory("${LIBSTONE_SOURCE_DIR}/cornerstone/Dynamo/host" deps/dynamo EXCLUDE_FROM_ALL)
    endfunction()
    skemata_add_dynamo()
  endif()
  add_executable(skml-ir-generate EXCLUDE_FROM_ALL ir/generate.cpp)
  target_link_libraries(skml-ir-generate PRIVATE ldynamo)
  set(ir_command "$<TARGET_FILE:skml-ir-generate>")
  set(ir_dep skml-ir-generate)
endif()

set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${generated}")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/algebra/dxa.hlang" SKEMATA_DXA_SOURCE)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/algebra/dxa.hlang")
configure_file(algebra/dxa_source.hpp.in "${generated}/dxa_source.hpp" @ONLY)
add_custom_command(OUTPUT "${generated}/skml_ir.h"
  COMMAND "${ir_command}" "${CMAKE_CURRENT_SOURCE_DIR}/ir/skml.ccamr.lua" "${generated}/skml_ir.h"
  DEPENDS "${ir_dep}" ir/skml.ccamr.lua
  VERBATIM)
add_custom_command(OUTPUT "${generated}/skml_ast.h"
  COMMAND "${asdlc_command}" --header "${generated}/skml_ast.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/grammar/skml.asdl"
  DEPENDS "${asdlc_dep}" grammar/skml.asdl
  VERBATIM)
add_custom_command(OUTPUT "${generated}/skml_parser.c"
  COMMAND "${aurocks_command}" --backend portable -o "${generated}/skml_parser.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/grammar/skml.g"
  DEPENDS "${aurocks_dep}" grammar/skml.g "${generated}/skml_ast.h"
  VERBATIM)

add_library(skemata_core SHARED
  src/parser.cpp src/algebra.cpp src/ir.cpp src/engine.cpp src/plugin.cpp
  src/script.cpp src/discovery.cpp
  "${generated}/skml_ast.h" "${generated}/skml_parser.c" "${generated}/skml_ir.h")
add_library(Skemata::skemata ALIAS skemata_core)
set_target_properties(skemata_core PROPERTIES
  EXPORT_NAME skemata OUTPUT_NAME skemata VERSION "${PROJECT_VERSION}"
  SOVERSION 0 WINDOWS_EXPORT_ALL_SYMBOLS ON C_VISIBILITY_PRESET hidden
  C_EXTENSIONS OFF CXX_EXTENSIONS OFF)
target_compile_features(skemata_core PUBLIC cxx_std_20 PRIVATE c_std_11)
target_include_directories(skemata_core PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
  PRIVATE "${generated}" "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(skemata_core PRIVATE Tourchstone::dynload)
if(TARGET Henpeck::henpeck)
  target_link_libraries(skemata_core PRIVATE Henpeck::henpeck)
else()
  # LanguageParser and the checked algebra evaluator are header-only.
  target_include_directories(skemata_core SYSTEM PRIVATE
    "${LIBSTONE_SOURCE_DIR}/cornerstone/Henpeck"
    "${LIBSTONE_SOURCE_DIR}/firestone"
    "${LIBSTONE_SOURCE_DIR}/headstone/SMTLIB2/include")
endif()
if(SKEMATA_WITH_SCRIPT_EXTENSIONS)
  target_link_libraries(skemata_core PRIVATE Tourchstone::extens1bl)
  target_compile_definitions(skemata_core PRIVATE SKEMATA_WITH_SCRIPT_EXTENSIONS=1)
endif()
libstone_warnings(skemata_core)

function(skemata_add_plugin target)
  add_library(${target} MODULE ${ARGN})
  set_target_properties(${target} PROPERTIES PREFIX ""
    C_EXTENSIONS OFF CXX_EXTENSIONS OFF
    C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/plugins"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/plugins")
  target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
  libstone_warnings(${target})
  list(APPEND skemata_plugins ${target})
  set(skemata_plugins "${skemata_plugins}" PARENT_SCOPE)
endfunction()

skemata_add_plugin(skemata_standard plugins/standard.c)
target_compile_features(skemata_standard PRIVATE c_std_11)
if(SKEMATA_WITH_SIMDETTE)
  if(NOT TARGET Simdette::simdette)
    function(skemata_add_simdette)
      set(SIMDETTE_BUILD_TESTS OFF)
      set(SIMDETTE_BUILD_EXAMPLES OFF)
      set(SIMDETTE_BUILD_BENCHMARKS OFF)
      set(SIMDETTE_BUILD_DOCS OFF)
      set(SIMDETTE_INSTALL OFF)
      add_subdirectory("${LIBSTONE_SOURCE_DIR}/leadstone/Simdette" deps/simdette EXCLUDE_FROM_ALL)
    endfunction()
    skemata_add_simdette()
  endif()
  target_sources(skemata_standard PRIVATE plugins/standard_simdette.cpp)
  target_compile_definitions(skemata_standard PRIVATE SKEMATA_STANDARD_USE_SIMDETTE=1)
  target_link_libraries(skemata_standard PRIVATE Simdette::simdette)
endif()

set(spec_install_dir "${CMAKE_INSTALL_DATADIR}/skemata/stdspec")
set(plugin_install_dir "${CMAKE_INSTALL_LIBDIR}/skemata/plugins")
if(WIN32)
  set(plugin_install_dir "${CMAKE_INSTALL_BINDIR}/skemata/plugins")
elseif(APPLE)
  set_target_properties(skemata_core PROPERTIES INSTALL_RPATH "@loader_path")
elseif(UNIX)
  set_target_properties(skemata_core PROPERTIES INSTALL_RPATH "$ORIGIN")
endif()

set(SKEMATA_ENABLED_FORMATS raw_octets utf8_text netstring)
include(cmake/StructuredText.cmake)
include(cmake/StructuredBinary.cmake)
include(cmake/MiscFormats.cmake)
include(cmake/Stdlib.cmake)

set(build_spec_dir "${CMAKE_CURRENT_BINARY_DIR}/stdspec")
foreach(format IN LISTS SKEMATA_ENABLED_FORMATS)
  set(spec "${CMAKE_CURRENT_SOURCE_DIR}/stdspec/${format}.skml")
  configure_file("${spec}" "${build_spec_dir}/${format}.skml" COPYONLY)
  install(FILES "${spec}" DESTINATION "${spec_install_dir}")
endforeach()

if(SKEMATA_BUILD_TOOLS)
  add_executable(skemata src/cli.cpp)
  target_link_libraries(skemata PRIVATE Skemata::skemata)
  add_dependencies(skemata ${skemata_plugins})
  libstone_warnings(skemata)
  file(RELATIVE_PATH lib_from_bin "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
  if(APPLE)
    set_target_properties(skemata PROPERTIES INSTALL_RPATH "@loader_path/${lib_from_bin}")
  elseif(UNIX)
    set_target_properties(skemata PROPERTIES INSTALL_RPATH "$ORIGIN/${lib_from_bin}")
  endif()
  get_filename_component(spec_full "${spec_install_dir}" ABSOLUTE BASE_DIR "${CMAKE_INSTALL_PREFIX}")
  get_filename_component(plugin_full "${plugin_install_dir}" ABSOLUTE BASE_DIR "${CMAKE_INSTALL_PREFIX}")
  file(RELATIVE_PATH specs_from_bin "${CMAKE_INSTALL_FULL_BINDIR}" "${spec_full}")
  file(RELATIVE_PATH plugins_from_bin "${CMAKE_INSTALL_FULL_BINDIR}" "${plugin_full}")
  target_compile_definitions(skemata PRIVATE
    SKEMATA_DEFAULT_STD_PATH="${build_spec_dir}"
    SKEMATA_DEFAULT_PLUGINS_PATH="$<TARGET_FILE_DIR:skemata_standard>"
    SKEMATA_STD_PATH_FROM_BIN="${specs_from_bin}"
    SKEMATA_PLUGINS_PATH_FROM_BIN="${plugins_from_bin}")
  install(TARGETS skemata RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()

install(TARGETS skemata_core EXPORT SkemataTargets
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(TARGETS ${skemata_plugins}
  LIBRARY DESTINATION "${plugin_install_dir}" RUNTIME DESTINATION "${plugin_install_dir}")
install(DIRECTORY include/skemata DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")

set(package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/Skemata")
configure_package_config_file(cmake/SkemataConfig.cmake.in SkemataConfig.cmake
  INSTALL_DESTINATION "${package_dir}")
write_basic_package_version_file(SkemataConfigVersion.cmake COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/SkemataConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/SkemataConfigVersion.cmake" DESTINATION "${package_dir}")
install(EXPORT SkemataTargets NAMESPACE Skemata:: DESTINATION "${package_dir}")

if(SKEMATA_BUILD_TESTS)
  enable_testing()
  add_executable(skemata_core_test tests/core.cpp)
  target_link_libraries(skemata_core_test PRIVATE Skemata::skemata)
  libstone_warnings(skemata_core_test)
  add_test(NAME skemata.core COMMAND skemata_core_test)
  if(SKEMATA_BUILD_TOOLS AND NOT CMAKE_CROSSCOMPILING)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
      set(script_tests)
      if(SKEMATA_WITH_SCRIPT_EXTENSIONS)
        if(NOT DEFINED EXTENS1BL_WITH_CCAMR OR EXTENS1BL_WITH_CCAMR)
          list(APPEND script_tests --ccamr)
        endif()
        if(NOT DEFINED EXTENS1BL_WITH_XTL OR EXTENS1BL_WITH_XTL)
          list(APPEND script_tests --xtl)
        endif()
        if(NOT DEFINED EXTENS1BL_WITH_LAZULI OR EXTENS1BL_WITH_LAZULI)
          list(APPEND script_tests --lazuli)
        endif()
      endif()
      add_test(NAME skemata.cli COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli.py" "$<TARGET_FILE:skemata>"
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts" ${script_tests})
      add_test(NAME skemata.formats COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/formats.py" "$<TARGET_FILE:skemata>"
        ${SKEMATA_ENABLED_FORMATS})
      foreach(suite IN ITEMS misc_formats structured_binary)
        add_test(NAME skemata.${suite} COMMAND "${Python3_EXECUTABLE}"
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/${suite}.py" "$<TARGET_FILE:skemata>")
      endforeach()
      if(skemata_structured_formats)
        add_test(NAME skemata.structured_text COMMAND "${Python3_EXECUTABLE}"
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/structured_text.py" "$<TARGET_FILE:skemata>"
          ${skemata_structured_formats})
      endif()
    endif()
  endif()
endif()
