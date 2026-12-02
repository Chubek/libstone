cmake_minimum_required(VERSION 3.20)
project(Dynamo LANGUAGES C CXX)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_CURRENT_BINARY_DIR)
  message(FATAL_ERROR "Configure Dynamo in a separate build directory with cmake -B")
endif()

include(CTest)
find_package(PkgConfig REQUIRED)
pkg_check_modules(JsonCpp REQUIRED IMPORTED_TARGET jsoncpp)

if(NOT TARGET Headstone::CCAMR)
  function(add_dynamo_ccamr)
    # EXCLUDE_FROM_ALL skips building CCAMR's tools; also skip registering its tests.
    set(BUILD_TESTING OFF)
    add_subdirectory(../../../headstone/CCAMR ccamr EXCLUDE_FROM_ALL)
  endfunction()
  add_dynamo_ccamr()
endif()

if(NOT TARGET blackstone)
  function(add_dynamo_blackstone)
    # EXCLUDE_FROM_ALL skips Blackstone's tools/tests; the rewrite adapter only
    # needs the library target and its vendored Lua.
    set(BLACKSTONE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(BLACKSTONE_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
    add_subdirectory(../../../blackstone blackstone EXCLUDE_FROM_ALL)
  endfunction()
  add_dynamo_blackstone()
endif()

add_library(ldynamo STATIC
  src/ccamr_ingest.cpp
  src/emit_c11.cpp
  src/facet.cpp
  src/ldynamo.cpp
  src/model.cpp
  src/adapters/analysis.cpp
  src/adapters/rewrite.cpp
  src/adapters/proof.cpp
  src/adapters/synthesis.cpp
)
set_target_properties(ldynamo PROPERTIES OUTPUT_NAME dynamo)
target_compile_features(ldynamo PUBLIC cxx_std_20)
target_include_directories(ldynamo PUBLIC include)
# Header-only Pebble include roots for the facet adapters. Adapters include only
# the Pebble they bind to; a compiled dependency (e.g. blackstone + Lua) is added
# by the worker that owns that adapter.
target_include_directories(ldynamo PRIVATE
  ../../../wetstone
  ../../../firestone
  ../../../headstone/SMTLIB2/include
  ../../../blackstone
  ../../../third_party/lua
)
target_link_libraries(ldynamo PRIVATE Headstone::CCAMR PkgConfig::JsonCpp blackstone)

add_executable(dynamo-host src/main.cpp)
target_link_libraries(dynamo-host PRIVATE ldynamo PkgConfig::JsonCpp)

add_executable(dynamo-init ../driver/dynamo-init.c)
set_target_properties(dynamo-init PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
target_compile_definitions(dynamo-init PRIVATE _POSIX_C_SOURCE=200809L)

add_executable(dynamo-validate ../tools/validator/src/dynamo_validate.cpp)
target_compile_features(dynamo-validate PRIVATE cxx_std_17)
target_include_directories(dynamo-validate PRIVATE ../../../third_party/valijson/include)
target_link_libraries(dynamo-validate PRIVATE PkgConfig::JsonCpp)

add_custom_target(dynamo ALL
  COMMAND "${CMAKE_COMMAND}" -E create_symlink
          "${CMAKE_CURRENT_SOURCE_DIR}/../driver/dynamo"
          "$<TARGET_FILE_DIR:dynamo-host>/dynamo"
  DEPENDS dynamo-host dynamo-init dynamo-validate
  VERBATIM
)

if(BUILD_TESTING)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(linear_example "${CMAKE_CURRENT_SOURCE_DIR}/../examples/01-linear-3ac")

  add_executable(dynamo-ccamr-ingest-test tests/ccamr_ingest_test.cpp)
  target_include_directories(dynamo-ccamr-ingest-test PRIVATE src)
  target_link_libraries(dynamo-ccamr-ingest-test PRIVATE ldynamo Headstone::CCAMR)
  add_test(NAME dynamo.ccamr-ingest COMMAND dynamo-ccamr-ingest-test "${linear_example}/facets")

  add_executable(dynamo-model-test tests/model_test.cpp)
  target_link_libraries(dynamo-model-test PRIVATE ldynamo)
  add_test(NAME dynamo.model COMMAND dynamo-model-test "${linear_example}")

  add_executable(dynamo-analysis-test tests/analysis_test.cpp)
  target_link_libraries(dynamo-analysis-test PRIVATE ldynamo)
  add_test(NAME dynamo.analysis COMMAND dynamo-analysis-test "${linear_example}")

  add_executable(dynamo-proof-test tests/proof_test.cpp)
  target_link_libraries(dynamo-proof-test PRIVATE ldynamo)
  add_test(NAME dynamo.proof COMMAND dynamo-proof-test)

  add_executable(dynamo-synthesis-test tests/synthesis_test.cpp)
  target_link_libraries(dynamo-synthesis-test PRIVATE ldynamo)
  add_test(NAME dynamo.synthesis COMMAND dynamo-synthesis-test)

  add_test(NAME dynamo.integration
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration.py"
            "$<TARGET_FILE_DIR:dynamo-host>/dynamo" "${CMAKE_C_COMPILER}"
            "${linear_example}" "${CMAKE_CURRENT_BINARY_DIR}"
  )
endif()
