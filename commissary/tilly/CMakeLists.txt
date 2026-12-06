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
add_custom_command(OUTPUT engine_source.cpp
  COMMAND "${PERL_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/src/embed.pl"
    tilly_engine_source "${CMAKE_CURRENT_SOURCE_DIR}/src/engine.lua" engine_source.cpp
  DEPENDS src/engine.lua src/embed.pl VERBATIM)
add_executable(tilly
  src/main.cpp src/manifest.cpp src/system.cpp src/web.cpp src/kernels.c src/meta.cpp
  src/sdk/value.cpp src/sdk/diagnostics.cpp src/sdk/environ.cpp
  src/sdk/directive.cpp src/sdk/frontend.cpp src/sdk/loader.cpp
  src/sdk/intrin.cpp src/sdk/kernel.cpp src/sdk/ffi.cpp
  src/sdk/executor.cpp src/sdk/host.cpp src/sdk/sdk.cpp
  TillyAST.c TillyParser.c engine_source.cpp)
set(TILLY_PRELUDES "Proc,Env,Type,Expr,SExpr,booleans,string,integer" CACHE STRING "Comma-separated Tilly preludes")
target_compile_definitions(tilly PRIVATE TILLY_PRELUDES="${TILLY_PRELUDES}")
target_compile_features(tilly PRIVATE cxx_std_20 c_std_11)
target_link_libraries(tilly PRIVATE ${CMAKE_DL_LIBS})
target_include_directories(tilly PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/src/sdk" "${CMAKE_CURRENT_BINARY_DIR}" "${stone}/headstone/CCAMR/include" "${stone}/millstone/kernels" "${stone}/third_party/valijson/include" "${stone}/third_party/libshell/third_party/taskflow/3rd-party")
set(modules symbols/booleans symbols/integer symbols/string std/parsers/peg std/ir/markup std/io/file std/io/path std/text/string std/imperative/proc
  std/expr/arithmetic std/data/sexpr std/system/core std/system/process std/system/fd std/types/core std/system/env std/system/dynamic
  std/web/http std/web/html std/web/json)
foreach(module IN LISTS modules)
  list(APPEND lua "${CMAKE_CURRENT_SOURCE_DIR}/${module}.lua")
endforeach()
list(APPEND lua "${CMAKE_CURRENT_SOURCE_DIR}/std/imperative/closure.lua")
list(APPEND lua "${CMAKE_CURRENT_SOURCE_DIR}/schemas/CLISpecs.schema.json@v1")
# Domainlets are generated from domainlet-src/*.domain into the checked-ignored
# domainlets/ directory before the library bundle is assembled.
set(domainlet_output "${CMAKE_CURRENT_SOURCE_DIR}/domainlets")
set(TILLY_CEPHYR "" CACHE FILEPATH "Cephyr driver used to emit the kernel catalogue")
# Native specs include C headers transitively. Run the content-preserving
# generator on each build so edits to those headers refresh the adapter.
add_custom_target(domainlets
  BYPRODUCTS "${domainlet_output}/index.json"
  COMMAND "${CMAKE_COMMAND}" -E env "CC=${CMAKE_C_COMPILER}"
    "${PERL_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/gen_domainlets.pl"
    --source "${CMAKE_CURRENT_SOURCE_DIR}/domainlet-src"
    --kernel-manifest "${CMAKE_CURRENT_SOURCE_DIR}/kernel-domainlets.json"
    --cephyr "${TILLY_CEPHYR}"
    --output "${domainlet_output}"
  COMMENT "Generating Tilly domainlets" VERBATIM)
add_dependencies(tilly domainlets)
add_custom_command(OUTPUT bundle.cpp
  COMMAND "${PERL_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/src/bundle.pl" --output bundle.cpp
    --domainlet-dir "${domainlet_output}" ${lua}
  DEPENDS src/bundle.pl "${domainlet_output}/index.json" ${lua} VERBATIM)
target_sources(tilly PRIVATE bundle.cpp)

# millstone/kernels binding: the host linker produces the loadable shim, while
# Cephyr emits the declaration interface used to validate and bind it.
add_library(tilly_millstone_kernels MODULE src/kernel_bind.c)
target_compile_features(tilly_millstone_kernels PRIVATE c_std_11)
target_include_directories(tilly_millstone_kernels PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include" "${stone}/millstone/kernels")
set_target_properties(tilly_millstone_kernels PROPERTIES PREFIX "" OUTPUT_NAME "tilly-kernels" C_VISIBILITY_PRESET default)
if(TILLY_CEPHYR AND EXISTS "${TILLY_CEPHYR}")
  add_custom_command(OUTPUT tilly-kernels.sexp
    COMMAND "${TILLY_CEPHYR}" --emit-interface=sexp
      -I "${CMAKE_CURRENT_SOURCE_DIR}/include" -I "${stone}/millstone/kernels"
      "${CMAKE_CURRENT_SOURCE_DIR}/src/kernel_manifest.c" -o tilly-kernels.sexp
    DEPENDS src/kernel_manifest.c VERBATIM)
  add_custom_target(tilly_kernel_catalogue ALL DEPENDS tilly-kernels.sexp)
endif()

if(BUILD_TESTING)
  add_test(NAME tilly_first_pass COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/run.sh" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME tilly_stdlib COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/stdlib.sh" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME tilly_domainlets COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/domainlets.sh" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME tilly_sync_kernels COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/sync_kernels.sh" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/sync_kernels.pl")
  add_test(NAME tilly_kernel_inventory COMMAND "${PERL_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/sync_kernels.pl" --check)
  add_test(NAME tilly_sdk COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/sdk/run.sh" "$<TARGET_FILE:tilly>" "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    if(TILLY_CEPHYR AND EXISTS "${TILLY_CEPHYR}")
      add_test(NAME tilly_kernel_domainlet COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/kernel_domainlet.sh"
        "$<TARGET_FILE:tilly>" "${TILLY_CEPHYR}")
    endif()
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

# Built explicitly, because not every toolchain provides static system libraries.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(tilly-domainlet-worker EXCLUDE_FROM_ALL src/domainlet_worker.cpp)
  target_compile_features(tilly-domainlet-worker PRIVATE cxx_std_20)
  target_include_directories(tilly-domainlet-worker PRIVATE "${stone}/headstone/CCAMR/include")
  target_link_options(tilly-domainlet-worker PRIVATE -static)
endif()
