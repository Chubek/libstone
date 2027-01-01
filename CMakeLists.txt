cmake_minimum_required(VERSION 3.20)
project(Libstone VERSION 0.1.0 LANGUAGES C CXX)
include(cmake/LibstoneBuild.cmake)

# Component-specific test options can also enable tests in an otherwise
# test-free aggregate configuration. CTest must discover them from this root.
enable_testing()

option(LIBSTONE_BUILD_COMPONENTS "Default to building the core Stone components" ON)
option(LIBSTONE_BUILD_CORNERSTONE "Default to building the core Cornerstone generators" OFF)
option(LIBSTONE_BUILD_ASDL "Build the native ASDL toolchain" "${LIBSTONE_BUILD_CORNERSTONE}")
option(LIBSTONE_BUILD_AUROCKS "Build the Aurocks parser generator" "${LIBSTONE_BUILD_CORNERSTONE}")
option(LIBSTONE_BUILD_P8CC "Build the Pascal-P8 compiler, interpreter and linter" OFF)
# Set up explicitly requested generators before consumers add host copies.
if(LIBSTONE_BUILD_P8CC)
  # Pascal-P8 needs the rewrite SDK. ExoML can reuse this runtime and compiler
  # instead of configuring a second, frontend-only ASDL.
  set(ASDL_WITH_REWRITERS ON)
  option(ASDL_BUILD_TOOLS "Build ASDL command-line tools" ON)
endif()
if(LIBSTONE_BUILD_ASDL OR LIBSTONE_BUILD_P8CC)
  option(ASDL_BUILD_TESTS "Build ASDL tests" "${LIBSTONE_BUILD_TESTS}")
  option(ASDL_BUILD_TOOLS "Build ASDL command-line tools" "${LIBSTONE_BUILD_TOOLS}")
  add_subdirectory(cornerstone/ASDL)
endif()
if(LIBSTONE_BUILD_AUROCKS AND LIBSTONE_BUILD_TOOLS)
  add_subdirectory(cornerstone/Aurocks)
endif()

# Add providers before their consumers so they can reuse existing targets.
add_subdirectory(leadstone)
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

option(LIBSTONE_BUILD_WASMUTILS "Build Limestone's standalone WebAssembly tools and libraries" OFF)
if(LIBSTONE_BUILD_WASMUTILS AND NOT LIBSTONE_BUILD_LIMESTONE)
  option(LIMESTONE_BUILD_TESTS "Build Limestone tests" "${LIBSTONE_BUILD_TESTS}")
  option(LIMESTONE_BUILD_TOOLS "Build Limestone command-line tools" "${LIBSTONE_BUILD_TOOLS}")
  add_subdirectory(limestone/wasmutils)
endif()

option(LIBSTONE_BUILD_TRACEML_SDK "Build the TraceML native extension SDK" OFF)
if(LIBSTONE_BUILD_TRACEML_SDK)
  add_subdirectory(limestone/traceml/sdk)
endif()

option(LIBSTONE_BUILD_CAPSULE "Build hermetic compilation capsules" OFF)
if(LIBSTONE_BUILD_CAPSULE)
  option(CAPSULE_BUILD_TESTS "Build Capsule tests" "${LIBSTONE_BUILD_TESTS}")
  option(CAPSULE_BUILD_TOOLS "Build Capsule tools" "${LIBSTONE_BUILD_TOOLS}")
  add_subdirectory(novostone/Capsule)
endif()

add_subdirectory(cornerstone)
add_subdirectory(archstone)
add_subdirectory(mortarstone)

option(LIBSTONE_BUILD_SKEMATA "Build the Skemata data exchange framework" OFF)
if(LIBSTONE_BUILD_SKEMATA)
  add_subdirectory(leadstone/Skemata)
endif()

# Quoinstone's modern document compiler can be built independently of the
# historical DomTeX dependency tree.
option(LIBSTONE_BUILD_QUOINSTONE "Build Quoinstone document processing" OFF)
if(LIBSTONE_BUILD_QUOINSTONE)
  option(QUOINSTONE_BUILD_TESTS "Build modern document tests" "${LIBSTONE_BUILD_TESTS}")
  add_subdirectory(quoinstone)
endif()
