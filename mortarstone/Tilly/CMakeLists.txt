cmake_minimum_required(VERSION 3.20)
project(Tilly LANGUAGES C CXX)
include(CTest)
include(GNUInstallDirs)
option(TILLY_BUILD_CLI "Build Tilly CLI and its tests" ON)
option(TILLY_WITH_KERNCC "Enable native KernCC kernel imports" ON)
option(TILLY_WITH_MLVM_AOT "Enable the MLVM ahead-of-time compiler (Linux AMD64)" OFF)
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
add_library(tilly_sdk SHARED
  src/manifest.cpp src/system.cpp src/web.cpp src/meta.cpp
  src/sdk/value.cpp src/sdk/diagnostics.cpp src/sdk/environ.cpp
  src/sdk/directive.cpp src/sdk/frontend.cpp src/sdk/loader.cpp
  src/sdk/intrin.cpp src/sdk/ffi.cpp
  src/sdk/executor.cpp src/sdk/host.cpp src/sdk/sdk.cpp
  TillyAST.c TillyParser.c engine_source.cpp)
add_library(Tilly::sdk ALIAS tilly_sdk)
set_target_properties(tilly_sdk PROPERTIES VERSION 1.0.0 SOVERSION 1
  CXX_VISIBILITY_PRESET default C_VISIBILITY_PRESET default VISIBILITY_INLINES_HIDDEN OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set_target_properties(tilly_sdk PROPERTIES INSTALL_RPATH "$ORIGIN")
endif()
target_include_directories(tilly_sdk PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<BUILD_INTERFACE:${stone}/headstone/CCAMR/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
if(TILLY_BUILD_CLI)
  add_executable(tilly src/main.cpp src/marble.cpp "${stone}/third_party/tomlc99/toml.c" marble_schema.cpp)
  target_link_libraries(tilly PRIVATE Tilly::sdk)
  target_compile_features(tilly PRIVATE cxx_std_20 c_std_11)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    file(RELATIVE_PATH tilly_lib_from_bin "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
    set_target_properties(tilly PROPERTIES INSTALL_RPATH "$ORIGIN/${tilly_lib_from_bin}")
  endif()
endif()
if(TILLY_WITH_MLVM_AOT)
  string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" tilly_processor)
  if(NOT TILLY_BUILD_CLI OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux"
      OR NOT tilly_processor MATCHES "^(x86_64|amd64)$")
    message(FATAL_ERROR "TILLY_WITH_MLVM_AOT requires the Tilly CLI and a Linux AMD64 build")
  endif()
  function(tilly_add_mlvm)
    if(NOT TARGET Sandstone::assembler)
      set(SANDSTONE_BUILD_ARCHML OFF)
      set(SANDSTONE_BUILD_ASSEMBLER ON)
      set(SANDSTONE_ASSEMBLER_DSYMAS ON)
      set(SANDSTONE_BUILD_COMPILER OFF)
      set(SANDSTONE_BUILD_SANDSLAB OFF)
      set(SANDSTONE_BUILD_TESTS OFF)
      set(SANDSTONE_BUILD_TOOLS OFF)
      add_subdirectory("${stone}/sandstone" "${CMAKE_CURRENT_BINARY_DIR}/aot-sandstone" EXCLUDE_FROM_ALL)
    endif()
    set(MLVM_BUILD_CLI OFF)
    set(MLVM_WITH_SANDSTONE ON)
    set(MLVM_WITH_ISL OFF)
    set(MLVM_WITH_FFI_CAPABILITIES OFF)
    set(MLVM_WITH_INTEROP_PLUGINS OFF)
    add_subdirectory("${stone}/novostone/MLVM" "${CMAKE_CURRENT_BINARY_DIR}/aot-mlvm" EXCLUDE_FROM_ALL)
  endfunction()
  if(NOT TARGET MLVM::bekern)
    tilly_add_mlvm()
  endif()
  get_target_property(tilly_bekern_definitions MLVM::bekern COMPILE_DEFINITIONS)
  if(NOT "MLVM_HAVE_SANDSTONE" IN_LIST tilly_bekern_definitions)
    message(FATAL_ERROR "Tilly AOT requires MLVM's BEKERN built with Sandstone assembly support")
  endif()
  get_target_property(tilly_sandstone_definitions Sandstone::assembler COMPILE_DEFINITIONS)
  if(NOT "SANDSTONE_ASM_DSYMAS=1" IN_LIST tilly_sandstone_definitions)
    message(FATAL_ERROR "Tilly AOT requires Sandstone's built-in AMD64 assembler profile")
  endif()
  target_sources(tilly PRIVATE src/aot_frontend.cpp src/aot_native.cpp)
  target_link_libraries(tilly PRIVATE MLVM::bekern)
endif()
set(TILLY_PRELUDES "Proc,Env,Type,Expr,SExpr,booleans,string,integer" CACHE STRING "Comma-separated Tilly preludes")
target_compile_definitions(tilly_sdk PRIVATE TILLY_PRELUDES="${TILLY_PRELUDES}" TILLY_WITH_KERNCC=$<BOOL:${TILLY_WITH_KERNCC}>)
target_compile_features(tilly_sdk PUBLIC cxx_std_20 PRIVATE c_std_11)
if(TILLY_BUILD_CLI)
  target_compile_definitions(tilly PRIVATE TILLY_PRELUDES="${TILLY_PRELUDES}"
    TILLY_WITH_MLVM_AOT=$<BOOL:${TILLY_WITH_MLVM_AOT}>)
endif()
# KernCC is built separately using its documented Makefile. DynLOAD and
# libffi provide checked native integer calls; Cephyr is no longer involved.
find_path(TILLY_JSON_INCLUDE_DIR nlohmann/json.hpp HINTS
  "${stone}/third_party/openaipp/third_party/nlohmann-json/single_include" REQUIRED)
# The CLI's lockfile hashing uses KernIR, so it still requires KernCC even if
# the SDK is configured without runtime kernel imports.
if(TILLY_WITH_KERNCC OR TILLY_BUILD_CLI)
  find_library(TILLY_KERNCC_LIBRARY NAMES kerncc HINTS "${stone}/millstone/kerncc/build" REQUIRED)
endif()
if(TILLY_WITH_KERNCC)
  find_library(TILLY_DYNLOAD_LIBRARY NAMES tdynload HINTS "${stone}/tourchstone/dynload/build" REQUIRED)
  find_path(TILLY_FFI_INCLUDE_DIR ffi.h REQUIRED)
  find_library(TILLY_FFI_LIBRARY NAMES ffi REQUIRED)
  set(TILLY_KERNCC_CATALOG "${stone}/millstone" CACHE PATH "Default Millstone catalog directory")
  set(TILLY_KERNIR_NEOTMG "${stone}/cornerstone/NeoTMG/bin/neotmg" CACHE FILEPATH "NeoTMG IDLGen executable")
  string(JOIN ":" tilly_kernel_includes ${CMAKE_C_IMPLICIT_INCLUDE_DIRECTORIES})
  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/src/sdk/kerncc_config.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/kerncc_config.hpp" @ONLY)
  target_sources(tilly_sdk PRIVATE src/sdk/kerncc_import.cpp)
  target_include_directories(tilly_sdk PRIVATE
    "${stone}/millstone/kerncc/include" "${stone}/cornerstone/Amalgam8/KernIR/include"
    "${stone}/tourchstone/dynidl/include" "${stone}/tourchstone/dynload" "${TILLY_FFI_INCLUDE_DIR}")
  target_link_libraries(tilly_sdk PRIVATE "${TILLY_KERNCC_LIBRARY}" "${TILLY_DYNLOAD_LIBRARY}" "${TILLY_FFI_LIBRARY}")
endif()
target_link_libraries(tilly_sdk PRIVATE ${CMAKE_DL_LIBS} "${TILLY_YAML_LIBRARY}" Threads::Threads)
target_include_directories(tilly_sdk PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/src/sdk" "${CMAKE_CURRENT_BINARY_DIR}" "${stone}/firestone/liblr" "${stone}/third_party/cpp-httplib" "${stone}/third_party/valijson/include" "${TILLY_JSON_INCLUDE_DIR}" "${stone}/third_party/libshell/third_party/taskflow/3rd-party" "${TILLY_YAML_INCLUDE_DIR}")
if(TILLY_BUILD_CLI)
  target_include_directories(tilly PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${stone}/third_party/tomlc99"
    "${stone}/cornerstone/Amalgam8/KernIR/include" "${TILLY_JSON_INCLUDE_DIR}")
  target_link_libraries(tilly PRIVATE "${TILLY_KERNCC_LIBRARY}")
endif()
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
target_sources(tilly_sdk PRIVATE bundle.cpp)
set_target_properties(tilly_sdk PROPERTIES EXPORT_NAME sdk)
install(TARGETS tilly_sdk EXPORT TillyTargets LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(EXPORT TillyTargets FILE TillyConfig.cmake NAMESPACE Tilly::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Tilly)
install(DIRECTORY include/tilly DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
if(TILLY_BUILD_CLI)
  install(TARGETS tilly RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(BUILD_TESTING AND TILLY_BUILD_CLI)
  add_test(NAME tilly_marble COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/marble.sh" "$<TARGET_FILE:tilly>")
  if(TILLY_WITH_MLVM_AOT AND NOT CMAKE_CROSSCOMPILING)
    add_test(NAME tilly_aot COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/aot.sh"
      "$<TARGET_FILE:tilly>" "${CMAKE_C_COMPILER}")
  endif()
  if(TILLY_WITH_KERNCC AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME tilly_kerncc COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/kerncc.sh"
      "$<TARGET_FILE:tilly>" "${stone}/millstone")
    set_tests_properties(tilly_kerncc PROPERTIES TIMEOUT 300)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
      add_executable(tilly_kerncc_integer "${stone}/tourchstone/dynidl/tests/integer.cpp")
      target_compile_features(tilly_kerncc_integer PRIVATE cxx_std_20)
      target_include_directories(tilly_kerncc_integer PRIVATE
        "${stone}/cornerstone/Amalgam8/KernIR/include" "${stone}/tourchstone/dynidl/include"
        "${stone}/tourchstone/dynload" "${TILLY_JSON_INCLUDE_DIR}" "${TILLY_FFI_INCLUDE_DIR}")
      target_link_libraries(tilly_kerncc_integer PRIVATE "${TILLY_KERNCC_LIBRARY}"
        "${TILLY_DYNLOAD_LIBRARY}" "${TILLY_FFI_LIBRARY}")
      add_test(NAME tilly_kerncc_integer COMMAND sh "${stone}/tourchstone/dynidl/tests/integer_fixture.sh"
        "$<TARGET_FILE:tilly_kerncc_integer>" "${TILLY_KERNIR_NEOTMG}" "${CMAKE_C_COMPILER}")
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
if(TILLY_BUILD_CLI)
  add_custom_target(tilly_check_stdlib ALL
    COMMAND $<TARGET_FILE:tilly> check "${CMAKE_CURRENT_SOURCE_DIR}/examples/MD2HTML.tly"
    DEPENDS tilly VERBATIM)
endif()
