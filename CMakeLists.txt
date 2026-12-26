cmake_minimum_required(VERSION 3.20)
project(Libstone VERSION 0.1.0 LANGUAGES C CXX)
include(cmake/LibstoneBuild.cmake)

# Component-specific test options can also enable tests in an otherwise
# test-free aggregate configuration. CTest must discover them from this root.
enable_testing()

option(LIBSTONE_BUILD_COMPONENTS "Default to building the core Stone components" ON)
option(LIBSTONE_BUILD_ASDL "Build the native ASDL toolchain" OFF)
option(LIBSTONE_BUILD_AUROCKS "Build the Aurocks parser generator" OFF)
if(LIBSTONE_BUILD_ASDL)
  option(ASDL_BUILD_TESTS "Build ASDL tests" "${LIBSTONE_BUILD_TESTS}")
  option(ASDL_BUILD_TOOLS "Build ASDL command-line tools" "${LIBSTONE_BUILD_TOOLS}")
  add_subdirectory(cornerstone/ASDL)
endif()
if(LIBSTONE_BUILD_AUROCKS AND LIBSTONE_BUILD_TOOLS)
  add_subdirectory(cornerstone/Aurocks)
endif()

# Add providers before their consumers so they can reuse existing targets.
foreach(component IN ITEMS headstone blackstone firestone sandstone limestone
    yellowstone tourchstone novostone wetstone weighstone moonstone flintstone millstone)
  string(TOUPPER "${component}" key)
  set(component_default "${LIBSTONE_BUILD_COMPONENTS}")
  if(component STREQUAL "yellowstone")
    set(component_default OFF)
  endif()
  option(LIBSTONE_BUILD_${key} "Build ${component}" "${component_default}")
  if(LIBSTONE_BUILD_${key})
    add_subdirectory(${component})
  endif()
endforeach()

option(LIBSTONE_BUILD_TRACEML_SDK "Build the TraceML native extension SDK" OFF)
if(LIBSTONE_BUILD_TRACEML_SDK)
  add_subdirectory(limestone/traceml/sdk)
endif()

# A dependency may already have configured Aurocks as a host tool.
if(LIBSTONE_BUILD_AUROCKS AND NOT TARGET aurocks_compiler)
  add_subdirectory(cornerstone/Aurocks)
endif()

option(LIBSTONE_BUILD_CEPHYR "Build the Cephyr C11 compiler driver" OFF)
option(LIBSTONE_BUILD_METAVECT "Build the MetaVect library and compiler" OFF)
option(LIBSTONE_BUILD_CAPSULE "Build hermetic compilation capsules" OFF)
if(LIBSTONE_BUILD_CAPSULE)
  option(CAPSULE_BUILD_TESTS "Build Capsule tests" "${LIBSTONE_BUILD_TESTS}")
  option(CAPSULE_BUILD_TOOLS "Build Capsule tools" "${LIBSTONE_BUILD_TOOLS}")
  add_subdirectory(novostone/Capsule)
endif()

option(LIBSTONE_BUILD_SHIBA30 "Build the Shiba30 syntax processor and application host" OFF)
if(LIBSTONE_BUILD_CEPHYR)
  option(CEPHYR_BUILD_TESTS "Build and register Cephyr tests" "${LIBSTONE_BUILD_TESTS}")
endif()
if(LIBSTONE_BUILD_METAVECT)
  option(METAVECT_BUILD_TESTS "Build the MetaVect tests" "${LIBSTONE_BUILD_TESTS}")
  option(METAVECT_BUILD_CLI "Build the metavectc command-line compiler" "${LIBSTONE_BUILD_TOOLS}")
endif()

# Optional Cornerstone projects have their own external dependencies.
foreach(component IN ITEMS Amalgam8 ArchBox Archon MetaVect LLSynth ArchVirt Dynamo)
  string(TOUPPER "${component}" key)
  option(LIBSTONE_BUILD_${key} "Build ${component}" OFF)
  if(LIBSTONE_BUILD_${key})
    if(component STREQUAL "Dynamo")
      add_subdirectory(cornerstone/Dynamo/host)
    else()
      add_subdirectory(cornerstone/${component})
    endif()
  endif()
endforeach()

if(LIBSTONE_BUILD_SHIBA30)
  add_subdirectory(cornerstone/Shiba30)
endif()

if(LIBSTONE_BUILD_CEPHYR)
  add_subdirectory(mortarstone/Cephyr)
endif()

option(LIBSTONE_BUILD_TILLY "Build the Tilly frontend and runner" OFF)
if(LIBSTONE_BUILD_TILLY)
  add_subdirectory(mortarstone/Tilly)
endif()

# Quoinstone's modern document compiler can be built independently of the
# historical DomTeX dependency tree.
option(LIBSTONE_BUILD_QUOINSTONE "Build Quoinstone document processing" OFF)
if(LIBSTONE_BUILD_QUOINSTONE)
  add_subdirectory(quoinstone)
endif()
