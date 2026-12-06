cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(SynthML VERSION 0.1.0 LANGUAGES C CXX)
  include(CTest)
endif()

include(GNUInstallDirs)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(SYNTHML_BUILD_TESTS "Enable the SynthML regression test" "${BUILD_TESTING}")

set(SYNTHML_AUROCKS "" CACHE FILEPATH "Path to the aurocks parser-generator executable")
set(SYNTHML_ASDLC "" CACHE FILEPATH "Path to the asdlc schema-compiler executable")

# ---------------------------------------------------------------------------
# Locate the two generators.  Prefer an explicit cache variable, then an
# existing CMake target, then a program in the build tree or on PATH.
# ---------------------------------------------------------------------------

set(_synthml_asdlc "")
if(SYNTHML_ASDLC)
  set(_synthml_asdlc "${SYNTHML_ASDLC}")
elseif(TARGET ASDL::asdlc)
  set(_synthml_asdlc "$<TARGET_FILE:ASDL::asdlc>")
elseif(TARGET asdlc)
  set(_synthml_asdlc "$<TARGET_FILE:asdlc>")
else()
  find_program(SYNTHML_ASDLC
    NAMES asdlc
    HINTS
      "${CMAKE_CURRENT_SOURCE_DIR}/../../../build/asdl"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../../build/asdl-build"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../../build/llsynth-alt"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../../build")
  if(SYNTHML_ASDLC)
    set(_synthml_asdlc "${SYNTHML_ASDLC}")
  endif()
endif()
if(NOT _synthml_asdlc)
  message(FATAL_ERROR
    "SynthML needs asdlc. Build it with "
    "'cmake -S cornerstone/ASDL -B build/asdl && cmake --build build/asdl', "
    "pass -DSYNTHML_ASDLC=/path/to/asdlc, or configure inside a tree that "
    "provides the ASDL::asdlc target.")
endif()

set(_synthml_aurocks "")
set(_synthml_aurocks_dep "")
if(SYNTHML_AUROCKS)
  set(_synthml_aurocks "${SYNTHML_AUROCKS}")
elseif(TARGET aurocks)
  set(_synthml_aurocks "$<TARGET_FILE:aurocks>")
  set(_synthml_aurocks_dep aurocks)
elseif(TARGET aurocks_compiler)
  add_executable(synthml_aurocks tools/aurocks_driver.cpp)
  target_compile_features(synthml_aurocks PRIVATE cxx_std_17)
  target_link_libraries(synthml_aurocks PRIVATE aurocks_compiler)
  set(_synthml_aurocks "$<TARGET_FILE:synthml_aurocks>")
  set(_synthml_aurocks_dep synthml_aurocks)
else()
  find_program(SYNTHML_AUROCKS
    NAMES aurocks
    HINTS
      "${CMAKE_CURRENT_SOURCE_DIR}/../../../build/aurocks"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../../build/llsynth-native-clean/bin"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../../build/llsynth-alt"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../../build")
  if(SYNTHML_AUROCKS)
    set(_synthml_aurocks "${SYNTHML_AUROCKS}")
  endif()
endif()
if(NOT _synthml_aurocks)
  message(FATAL_ERROR
    "SynthML needs aurocks. Build it with "
    "'cmake -S cornerstone/Aurocks -B build/aurocks -DLIBSTONE_BUILD_TOOLS=ON && cmake --build build/aurocks', "
    "pass -DSYNTHML_AUROCKS=/path/to/aurocks, or configure inside a tree that "
    "provides the aurocks or aurocks_compiler target.")
endif()

# ---------------------------------------------------------------------------
# Generated AST and parser.
# ---------------------------------------------------------------------------

set(SYNTHML_AST_HEADER "${CMAKE_CURRENT_BINARY_DIR}/synthml_ast.h")
set(SYNTHML_AST_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/synthml_ast.c")
set(SYNTHML_PARSER_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/parser.c")

add_custom_command(
  OUTPUT "${SYNTHML_AST_HEADER}" "${SYNTHML_AST_SOURCE}"
  COMMAND "${_synthml_asdlc}" --header "${SYNTHML_AST_HEADER}" --source "${SYNTHML_AST_SOURCE}"
          "${CMAKE_CURRENT_SOURCE_DIR}/SynthML.asdl"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/SynthML.asdl"
  COMMENT "Generating SynthML ASDL AST"
  VERBATIM)

add_custom_command(
  OUTPUT "${SYNTHML_PARSER_SOURCE}"
  COMMAND "${_synthml_aurocks}" "${CMAKE_CURRENT_SOURCE_DIR}/synthml.g" -o "${SYNTHML_PARSER_SOURCE}"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/synthml.g" "${SYNTHML_AST_HEADER}" ${_synthml_aurocks_dep}
  COMMENT "Generating SynthML parser"
  VERBATIM)

add_library(synthml_parser STATIC "${SYNTHML_PARSER_SOURCE}" "${SYNTHML_AST_SOURCE}")
add_library(SynthML::parser ALIAS synthml_parser)
set_target_properties(synthml_parser PROPERTIES
  C_STANDARD 11
  C_STANDARD_REQUIRED ON
  C_EXTENSIONS OFF
  POSITION_INDEPENDENT_CODE ON)
target_include_directories(synthml_parser
  PUBLIC "${CMAKE_CURRENT_BINARY_DIR}"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_executable(synthml src/main.cpp src/emit.cpp)
add_executable(SynthML::synthml ALIAS synthml)
target_compile_features(synthml PRIVATE cxx_std_17)
target_include_directories(synthml PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(synthml PRIVATE synthml_parser)

# The generated C11 header contains one legacy builtin helper that stores an
# integer enum through an enum field.  GCC/Clang accept that in C but require
# -fpermissive when the same header is included from C++; the helper is not
# used by SynthML.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set_source_files_properties(src/emit.cpp PROPERTIES COMPILE_OPTIONS "-fpermissive")
endif()

install(TARGETS synthml RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

if(SYNTHML_BUILD_TESTS)
  enable_testing()
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME synthml.tests
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_synthml.py"
        --synthml "$<TARGET_FILE:synthml>"
        --driver "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/llsynth.pl"
        --work-dir "${CMAKE_CURRENT_BINARY_DIR}")
  endif()
endif()
