cmake_minimum_required(VERSION 3.20)
project(Tilly LANGUAGES C CXX)
include(CTest)
find_package(Perl REQUIRED)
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
add_executable(tilly src/main.cpp src/manifest.cpp src/system.cpp src/web.cpp src/kernels.c TillyAST.c TillyParser.c)
set(TILLY_PRELUDES "Proc,Env,Type,Expr,SExpr,booleans,string,integer" CACHE STRING "Comma-separated Tilly preludes")
target_compile_definitions(tilly PRIVATE TILLY_PRELUDES="${TILLY_PRELUDES}")
target_compile_features(tilly PRIVATE cxx_std_20 c_std_11)
target_link_libraries(tilly PRIVATE ${CMAKE_DL_LIBS})
target_include_directories(tilly PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${stone}/headstone/CCAMR/include" "${stone}/millstone/kernels" "${stone}/third_party/valijson/include" "${stone}/third_party/libshell/third_party/taskflow/3rd-party")
set(modules symbols/booleans symbols/integer symbols/string std/parsers/peg std/ir/markup std/io/file std/imperative/proc
  std/expr/arithmetic std/data/sexpr std/system/core std/system/process std/system/fd std/types/core std/system/env std/system/dynamic
  std/web/http std/web/html std/web/json)
foreach(module IN LISTS modules)
  list(APPEND lua "${CMAKE_CURRENT_SOURCE_DIR}/${module}.lua")
endforeach()
list(APPEND lua "${CMAKE_CURRENT_SOURCE_DIR}/src/pass.lua" "${CMAKE_CURRENT_SOURCE_DIR}/schemas/CLISpecs.schema.json@v1")
add_custom_command(OUTPUT bundle.cpp
  COMMAND "${PERL_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/src/bundle.pl" --output bundle.cpp ${lua}
  DEPENDS src/bundle.pl ${lua} VERBATIM)
target_sources(tilly PRIVATE bundle.cpp)
if(BUILD_TESTING)
  add_test(NAME tilly_first_pass COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/run.sh" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}")
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME tilly_web COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/web.py" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}")
  endif()
endif()
add_custom_target(tilly_check_stdlib ALL
  COMMAND $<TARGET_FILE:tilly> check "${CMAKE_CURRENT_SOURCE_DIR}/examples/MD2HTML.tly"
  DEPENDS tilly VERBATIM)
