set(SKEMATA_WITH_NNG "AUTO" CACHE STRING "Enable the Skemata NNG RPC transport (AUTO, ON, or OFF)")
set_property(CACHE SKEMATA_WITH_NNG PROPERTY STRINGS AUTO ON OFF)
set(SKEMATA_NNG_SOURCE_DIR "${LIBSTONE_THIRD_PARTY_DIR}/libshell/third_party/nng" CACHE PATH
  "Complete NNG source tree to use if no installed NNG library is found")
if(NOT SKEMATA_WITH_NNG MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "SKEMATA_WITH_NNG must be AUTO, ON, or OFF")
endif()

add_library(skemata_stdlib SHARED stdlib/rpc.cpp stdlib/nng.cpp)
add_library(Skemata::stdlib ALIAS skemata_stdlib)
set_target_properties(skemata_stdlib PROPERTIES EXPORT_NAME stdlib VERSION "${PROJECT_VERSION}"
  SOVERSION 0 WINDOWS_EXPORT_ALL_SYMBOLS ON CXX_EXTENSIONS OFF)
target_compile_features(skemata_stdlib PUBLIC cxx_std_20)
target_include_directories(skemata_stdlib PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
libstone_warnings(skemata_stdlib)

function(skemata_add_nng)
  # Apply vendored options only in this subdirectory.
  set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
  set(BUILD_SHARED_LIBS OFF)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  set(NNG_TESTS OFF)
  set(NNG_TOOLS OFF)
  set(NNG_ENABLE_NNGCAT OFF)
  set(NNG_ENABLE_TLS OFF)
  add_subdirectory("${SKEMATA_NNG_SOURCE_DIR}" deps/skemata-nng EXCLUDE_FROM_ALL)
  set_target_properties(nng PROPERTIES C_VISIBILITY_PRESET hidden)
endfunction()

set(skemata_nng_target "")
if(NOT SKEMATA_WITH_NNG STREQUAL "OFF")
  if(NOT TARGET nng::nng AND NOT TARGET nng)
    find_package(nng CONFIG QUIET)
  endif()
  if(TARGET nng::nng)
    set(skemata_nng_target nng::nng)
  elseif(TARGET nng)
    set(skemata_nng_target nng)
  else()
    find_path(SKEMATA_NNG_INCLUDE_DIR NAMES nng/nng.h)
    find_library(SKEMATA_NNG_LIBRARY NAMES nng)
    mark_as_advanced(SKEMATA_NNG_INCLUDE_DIR SKEMATA_NNG_LIBRARY)
    if(SKEMATA_NNG_INCLUDE_DIR AND SKEMATA_NNG_LIBRARY)
      add_library(skemata_nng_external UNKNOWN IMPORTED)
      set_target_properties(skemata_nng_external PROPERTIES
        IMPORTED_LOCATION "${SKEMATA_NNG_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${SKEMATA_NNG_INCLUDE_DIR}")
      set(skemata_nng_target skemata_nng_external)
    elseif(EXISTS "${SKEMATA_NNG_SOURCE_DIR}/src/core/CMakeLists.txt" AND
           EXISTS "${SKEMATA_NNG_SOURCE_DIR}/include/nng/nng.h" AND
           EXISTS "${SKEMATA_NNG_SOURCE_DIR}/CMakeLists.txt")
      skemata_add_nng()
      set(skemata_nng_target nng)
    endif()
  endif()

  if(skemata_nng_target)
    target_compile_definitions(skemata_stdlib PRIVATE SKEMATA_WITH_NNG=1)
    target_link_libraries(skemata_stdlib PRIVATE "${skemata_nng_target}")
    message(STATUS "Skemata NNG transport enabled (${skemata_nng_target})")
  else()
    set(skemata_nng_unavailable
      "NNG headers and library were not found and ${SKEMATA_NNG_SOURCE_DIR} is not a complete NNG source tree. Install NNG or set SKEMATA_NNG_SOURCE_DIR to complete local sources.")
    if(SKEMATA_WITH_NNG STREQUAL "ON")
      message(FATAL_ERROR "Skemata NNG transport requested: ${skemata_nng_unavailable}")
    endif()
    message(STATUS "Skemata NNG transport disabled: ${skemata_nng_unavailable}")
  endif()
endif()

install(TARGETS skemata_stdlib EXPORT SkemataTargets
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

if(SKEMATA_BUILD_TESTS)
  add_executable(skemata_stdlib_test tests/stdlib.cpp)
  target_link_libraries(skemata_stdlib_test PRIVATE Skemata::stdlib)
  libstone_warnings(skemata_stdlib_test)
  add_test(NAME skemata.stdlib.rpc COMMAND skemata_stdlib_test)
  if(skemata_nng_target)
    find_package(Threads REQUIRED)
    target_link_libraries(skemata_stdlib_test PRIVATE Threads::Threads)
    target_compile_definitions(skemata_stdlib_test PRIVATE SKEMATA_TEST_NNG=1)
    add_test(NAME skemata.stdlib.nng COMMAND skemata_stdlib_test nng)
    set_tests_properties(skemata.stdlib.nng PROPERTIES TIMEOUT 20)
  endif()
endif()
