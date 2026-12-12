cmake_minimum_required(VERSION 3.20)
project(Tilly LANGUAGES C CXX)
include(CTest)
find_package(Perl REQUIRED)
find_path(TILLY_YAML_INCLUDE_DIR yaml.h REQUIRED)
find_library(TILLY_YAML_LIBRARY yaml REQUIRED)
find_package(Threads REQUIRED)
get_filename_component(stone "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(asdl "${stone}/cornerstone/ASDL/scripts/asdl.pl")
set(aurocks "${stone}/cornerstone/Aurocks/scripts/aurocks.pl")
add_custom_command(OUTPUT TillyAST.h TillyAST.c
  COMMAND "${PERL_EXECUTABLE}" "${asdl}" --header TillyAST.h --source TillyAST.c "${CMAKE_CURRENT_SOURCE_DIR}/Tilly.asdl"
  DEPENDS Tilly.asdl "${asdl}" VERBATIM)
add_custom_command(OUTPUT TillyParser.c
  COMMAND "${CMAKE_COMMAND}" "-DPERL=${PERL_EXECUTABLE}" "-DGENERATOR=${aurocks}"
    "-DGRAMMAR=${CMAKE_CURRENT_SOURCE_DIR}/Tilly.g" "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/TillyParser.c"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/generate.cmake"
  DEPENDS Tilly.g generate.cmake "${aurocks}" VERBATIM)
add_custom_command(OUTPUT engine_source.cpp
  COMMAND "${PERL_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/src/embed.pl"
    tilly_engine_source "${CMAKE_CURRENT_SOURCE_DIR}/src/engine.lua" engine_source.cpp
  DEPENDS src/engine.lua src/embed.pl VERBATIM)
add_custom_command(OUTPUT marble_schema.cpp
  COMMAND "${PERL_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/src/embed.pl"
    tilly_marble_schema "${CMAKE_CURRENT_SOURCE_DIR}/schemas/Marble.schema.json@v1" marble_schema.cpp
  DEPENDS src/embed.pl schemas/Marble.schema.json@v1 VERBATIM)
add_executable(tilly
  src/marble.cpp src/marble_sha.c "${stone}/third_party/tomlc99/toml.c" marble_schema.cpp
  src/main.cpp src/manifest.cpp src/system.cpp src/web.cpp src/meta.cpp
  src/sdk/value.cpp src/sdk/diagnostics.cpp src/sdk/environ.cpp
  src/sdk/directive.cpp src/sdk/frontend.cpp src/sdk/loader.cpp
  src/sdk/intrin.cpp src/sdk/ffi.cpp src/sdk/kernels.cpp
  src/sdk/executor.cpp src/sdk/host.cpp src/sdk/sdk.cpp
  TillyAST.c TillyParser.c engine_source.cpp)
set(TILLY_PRELUDES "Proc,Env,Type,Expr,SExpr,booleans,string,integer" CACHE STRING "Comma-separated Tilly preludes")
target_compile_definitions(tilly PRIVATE TILLY_PRELUDES="${TILLY_PRELUDES}")
target_compile_features(tilly PRIVATE cxx_std_20 c_std_11)
if(NOT TARGET Cephyr::Runtime)
  add_subdirectory("${stone}/cornerstone/Cephyr/runtime" cephyr-runtime)
endif()
target_link_libraries(tilly PRIVATE Cephyr::Runtime ${CMAKE_DL_LIBS} "${TILLY_YAML_LIBRARY}" Threads::Threads)
target_include_directories(tilly PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/src/sdk" "${CMAKE_CURRENT_BINARY_DIR}" "${stone}/headstone/CCAMR/include" "${stone}/firestone/liblr" "${stone}/third_party/cpp-httplib" "${stone}/third_party/valijson/include" "${stone}/third_party/libshell/third_party/taskflow/3rd-party" "${TILLY_YAML_INCLUDE_DIR}" "${stone}/third_party/tomlc99" "${stone}/millstone/kernels")
set(modules symbols/booleans symbols/integer symbols/string std/parsers/peg std/ir/markup std/io/file std/io/path std/text/string std/imperative/proc
  std/expr/arithmetic std/data/sexpr std/system/core std/system/process std/system/fd std/types/core std/system/env std/system/dynamic
  std/web/http std/web/html std/web/json)
foreach(module IN LISTS modules)
  list(APPEND lua "${CMAKE_CURRENT_SOURCE_DIR}/${module}.lua")
endforeach()
list(APPEND lua "${CMAKE_CURRENT_SOURCE_DIR}/std/imperative/closure.lua")
list(APPEND lua "${CMAKE_CURRENT_SOURCE_DIR}/schemas/CLISpecs.schema.json@v1")
add_custom_command(OUTPUT bundle.cpp
  COMMAND "${PERL_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/src/bundle.pl" --output bundle.cpp ${lua}
  DEPENDS src/bundle.pl ${lua} VERBATIM)
target_sources(tilly PRIVATE bundle.cpp)

if(BUILD_TESTING)
  add_test(NAME tilly_marble COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/marble.sh" "$<TARGET_FILE:tilly>")
  set(TILLY_TEST_CEPHYR "" CACHE FILEPATH
      "Cephyr executable for the opt-in tilly_kernels test (Linux x86-64); the cephyr target is used when it exists")
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    if(TARGET cephyr)
      add_test(NAME tilly_kernels COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/kernels.sh"
        "$<TARGET_FILE:tilly>" "$<TARGET_FILE:cephyr>")
    elseif(TILLY_TEST_CEPHYR)
      add_test(NAME tilly_kernels COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/kernels.sh"
        "$<TARGET_FILE:tilly>" "${TILLY_TEST_CEPHYR}")
    endif()
    if(TEST tilly_kernels)
      # The test builds several small native bridges with the host compiler
      # and one deliberately slow compiler invocation. Use the configured C
      # compiler rather than relying on the test process's PATH.
      set_tests_properties(tilly_kernels PROPERTIES TIMEOUT 300
        ENVIRONMENT "CC=${CMAKE_C_COMPILER};AR=${CMAKE_AR}")
    endif()
  endif()
  add_test(NAME tilly_first_pass COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/run.sh" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME tilly_stdlib COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/stdlib.sh" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME tilly_sdk COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/sdk/run.sh" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME tilly_meta COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/meta.sh" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME tilly_web COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/web.py" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}")
  endif()
  add_executable(tilly_closure_cells tests/closure_cells.cpp)
  target_compile_features(tilly_closure_cells PRIVATE cxx_std_20)
  target_include_directories(tilly_closure_cells PRIVATE "${stone}/headstone/CCAMR/include")
  target_link_libraries(tilly_closure_cells PRIVATE ${CMAKE_DL_LIBS})
  add_test(NAME tilly_closure_cells COMMAND tilly_closure_cells
    "${CMAKE_CURRENT_SOURCE_DIR}/std/imperative/closure.lua" "${CMAKE_CURRENT_SOURCE_DIR}/tests/closure_cells.lua")
  add_test(NAME tilly_closures COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/closures.sh" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
add_custom_target(tilly_check_stdlib ALL
  COMMAND $<TARGET_FILE:tilly> check "${CMAKE_CURRENT_SOURCE_DIR}/examples/MD2HTML.tly"
  DEPENDS tilly VERBATIM)
