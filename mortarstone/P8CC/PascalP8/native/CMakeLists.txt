cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(PascalP8Native LANGUAGES C CXX)
endif()
include(GNUInstallDirs)

set(pascalp8_source "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(archml_source "${CMAKE_CURRENT_SOURCE_DIR}/../../../../archstone/ArchML")
set(PASCALP8_ARCHML_NATIVE_SOURCE "" CACHE PATH
    "Already-generated ArchML AMD64/SysVAMD64 native backend source directory")
option(PASCALP8_NATIVE_BUILD_TESTS "Build Pascal-P8 native differential tests" ON)

if(NOT TARGET P8Code::P8Code)
  if(EXISTS "${pascalp8_source}/../P8Code/CMakeLists.txt")
    if(NOT DEFINED P8CODE_BUILD_TESTS)
      set(P8CODE_BUILD_TESTS OFF)
    endif()
    add_subdirectory("${pascalp8_source}/../P8Code" p8code)
  else()
    find_package(P8Code CONFIG REQUIRED)
  endif()
endif()

if(NOT TARGET ArchML::Backend AND NOT PASCALP8_ARCHML_NATIVE_SOURCE)
  find_package(ArchMLBackend CONFIG QUIET)
endif()
if(NOT TARGET ArchML::Backend)
  set(archml_generated "${PASCALP8_ARCHML_NATIVE_SOURCE}")
  if(NOT archml_generated)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(archml_generated "${CMAKE_CURRENT_BINARY_DIR}/archml-amd64")
    set(archdb "${CMAKE_CURRENT_BINARY_DIR}/amd64.archdb")
    execute_process(
      COMMAND "${Python3_EXECUTABLE}" -m archml compile stdspec/amd64/root.arch -o "${archdb}"
      WORKING_DIRECTORY "${archml_source}"
      RESULT_VARIABLE archdb_status)
    if(NOT archdb_status EQUAL 0)
      message(FATAL_ERROR "Could not compile the canonical AMD64 ArchDB (${archdb_status})")
    endif()
    execute_process(
      COMMAND "${Python3_EXECUTABLE}" tools/archml-irgen gated --archdb "${archdb}"
              --profile native --abi SysVAMD64 --no-oracle -o "${archml_generated}"
      WORKING_DIRECTORY "${archml_source}"
      RESULT_VARIABLE irgen_status)
    if(NOT irgen_status EQUAL 0)
      message(FATAL_ERROR
        "ArchML AMD64 native generator failed (${irgen_status}). Make archbe.irgen available "
        "on PYTHONPATH, set ArchMLBackend_DIR, or set PASCALP8_ARCHML_NATIVE_SOURCE.")
    endif()
  endif()
  add_subdirectory("${archml_generated}" "${CMAKE_CURRENT_BINARY_DIR}/archml-build" EXCLUDE_FROM_ALL)
endif()

add_library(pascalp8_native STATIC "${pascalp8_source}/src/native_backend.cpp")
add_library(PascalP8::Native ALIAS pascalp8_native)
target_compile_features(pascalp8_native PUBLIC cxx_std_20)
target_include_directories(pascalp8_native PUBLIC "${pascalp8_source}/include")
target_link_libraries(pascalp8_native PRIVATE P8Code::P8Code ArchML::Backend)

add_executable(pascalp8_native_cli "${pascalp8_source}/src/native_main.cpp")
set_target_properties(pascalp8_native_cli PROPERTIES OUTPUT_NAME pascal-p8-native)
target_link_libraries(pascalp8_native_cli PRIVATE pascalp8_native P8Code::P8Code)

add_library(pascalp8_native_runtime STATIC trap.c)
add_library(PascalP8::NativeRuntime ALIAS pascalp8_native_runtime)
target_compile_features(pascalp8_native_runtime PRIVATE c_std_11)

install(TARGETS pascalp8_native_cli pascalp8_native_runtime
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})

if(PASCALP8_NATIVE_BUILD_TESTS AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
   AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$" AND NOT CMAKE_CROSSCOMPILING
   AND TARGET p8code_cli)
  enable_testing()
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME pascalp8.native
    COMMAND "${Python3_EXECUTABLE}" "${pascalp8_source}/tests/native.py"
            --p8code "$<TARGET_FILE:p8code_cli>"
            --native "$<TARGET_FILE:pascalp8_native_cli>"
            --runtime "$<TARGET_FILE:pascalp8_native_runtime>"
            --cc "${CMAKE_C_COMPILER}")
  if(TARGET pascalp8_cli)
    add_test(NAME pascalp8.native_frontend
      COMMAND "${Python3_EXECUTABLE}" "${pascalp8_source}/tests/native.py"
              --p8code "$<TARGET_FILE:p8code_cli>"
              --native "$<TARGET_FILE:pascalp8_native_cli>"
              --runtime "$<TARGET_FILE:pascalp8_native_runtime>"
              --cc "${CMAKE_C_COMPILER}"
              --frontend "$<TARGET_FILE:pascalp8_cli>")
  endif()
endif()
