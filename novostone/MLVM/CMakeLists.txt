cmake_minimum_required(VERSION 3.20)
project(MLVM LANGUAGES C CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  include(CTest)
endif()
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(Threads REQUIRED)

set(mlvm_repository "${CMAKE_CURRENT_SOURCE_DIR}/../..")

option(MLVM_WITH_ISL "Enable native polyhedral kernel execution when ISL is available" ON)
option(MLVM_WITH_SANDSTONE "Use the Sandstone assembler SDK when available" ON)
option(MLVM_WITH_INTEROP_PLUGINS "Use Tourchstone and SequentIR targets for native interop plugins when available" ON)
option(MLVM_WITH_FFI_CAPABILITIES "Use Tourchstone targets for live FFI capabilities when available" ON)
set(mlvm_cli_default OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(mlvm_cli_default ON)
endif()
option(MLVM_BUILD_CLI "Build the MLVM IR and scripting command-line tool (Linux)" ${mlvm_cli_default})
set(MLVM_VMWEAVE "" CACHE FILEPATH "Optional Limestone vmweave-cli for MLVM integration tests")
if(MLVM_WITH_ISL)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(MLVM_ISL QUIET IMPORTED_TARGET isl)
  endif()
endif()

if(NOT TARGET Tourchstone::extens1bl)
  find_package(Extens1bl CONFIG QUIET)
endif()
if(NOT TARGET Tourchstone::extens1bl)
  function(mlvm_add_extens1bl)
    if(NOT DEFINED EXTENS1BL_BUILD_TESTS)
      set(EXTENS1BL_BUILD_TESTS OFF)
    endif()
    add_subdirectory("${mlvm_repository}/tourchstone/extens1bl"
      "${CMAKE_CURRENT_BINARY_DIR}/extens1bl")
  endfunction()
  mlvm_add_extens1bl()
endif()

add_library(mlvm INTERFACE)
add_library(MLVM::mlvm ALIAS mlvm)
target_compile_features(mlvm INTERFACE c_std_11)
target_include_directories(mlvm INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/compat>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

function(mlvm_forward_header old_path new_path)
  set(header "${CMAKE_CURRENT_BINARY_DIR}/compat/MLVM/${old_path}")
  file(GENERATE OUTPUT "${header}" CONTENT "#pragma once\n#include <MLVM/${new_path}>\n")
  get_filename_component(directory "${old_path}" DIRECTORY)
  install(FILES "${header}" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/MLVM/${directory}")
endfunction()
mlvm_forward_header(bekern/bekern.h backend/native.h)
mlvm_forward_header(bekern/modules.h backend/native_modules.h)
mlvm_forward_header(ilkern/ilkern.h ir/compiler.h)
mlvm_forward_header(ilkern/modules.h ir/compiler_modules.h)
mlvm_forward_header(runtime/langsys.h runtime/records.h)
mlvm_forward_header(optimization/langsys.h optimization/operations.h)

add_library(mlvm_bekern STATIC
  backend/native.cpp
  backend/architecture.cpp
  backend/binary_formats.cpp
  backend/codegen.cpp
  backend/isel.cpp
  backend/layout.cpp
  backend/peephole.cpp
  backend/regalloc.cpp
  backend/schedule.cpp)
add_library(MLVM::bekern ALIAS mlvm_bekern)
set_target_properties(mlvm_bekern PROPERTIES EXPORT_NAME bekern
  CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)
target_compile_features(mlvm_bekern PRIVATE cxx_std_20)
target_link_libraries(mlvm_bekern PUBLIC MLVM::mlvm)
set(mlvm_enable_sandstone OFF)
if(MLVM_WITH_SANDSTONE)
  if(NOT TARGET Sandstone::assembler)
    find_package(Sandstone CONFIG QUIET)
  endif()
  if(TARGET Sandstone::assembler)
    set(mlvm_enable_sandstone ON)
    target_compile_definitions(mlvm_bekern PRIVATE MLVM_HAVE_SANDSTONE)
    target_link_libraries(mlvm_bekern PRIVATE Sandstone::assembler)
  else()
    message(STATUS "Sandstone assembler SDK unavailable; BEKERN assembly is disabled")
  endif()
endif()

add_library(mlvm_ilkern STATIC
  ir/compiler.cpp
  ir/core.cpp
  analyzer/ir_analysis.cpp
  optimization/transforms.cpp
  ir/lowering.cpp
  ir/compute.cpp
  dialect/kernels.cpp
  syntax/import.cpp
  runtime/metaprogramming.cpp
  backend/bridge.cpp
  concurrency/operations.cpp
  extcc/operations.cpp
  ffi/operations.cpp
  optimization/pgo.cpp
  optimization/pgo_train.cpp
  optimization/pgo_native.cpp
  optimization/pgo_pipeline.cpp)
add_library(MLVM::ilkern ALIAS mlvm_ilkern)
set_target_properties(mlvm_ilkern PROPERTIES EXPORT_NAME ilkern
  CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)
target_compile_features(mlvm_ilkern PRIVATE cxx_std_20)
target_link_libraries(mlvm_ilkern PUBLIC MLVM::mlvm PRIVATE MLVM::bekern Tourchstone::extens1bl)
set(mlvm_enable_isl OFF)
if(MLVM_WITH_ISL AND MLVM_ISL_FOUND)
  set(mlvm_enable_isl ON)
  target_sources(mlvm_ilkern PRIVATE polyhedral/isl.cpp)
  target_link_libraries(mlvm_ilkern PRIVATE PkgConfig::MLVM_ISL)
  target_compile_definitions(mlvm_ilkern PRIVATE MLVM_HAVE_ISL)
endif()

function(mlvm_component component)
  add_library("mlvm_${component}" STATIC ${ARGN})
  add_library("MLVM::${component}" ALIAS "mlvm_${component}")
  set_target_properties("mlvm_${component}" PROPERTIES
    EXPORT_NAME "${component}" C_EXTENSIONS OFF CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON)
  target_compile_features("mlvm_${component}" PRIVATE cxx_std_20)
  target_link_libraries("mlvm_${component}" PUBLIC MLVM::mlvm)
endfunction()

mlvm_component(ir ir/ir.cpp)
target_include_directories(mlvm_ir SYSTEM PRIVATE "${mlvm_repository}/headstone/CCAMR/include")

mlvm_component(dialect dialect/registry.cpp)
target_compile_features(mlvm_dialect INTERFACE cxx_std_17)

add_library(mlvm_scripting INTERFACE)
add_library(MLVM::scripting ALIAS mlvm_scripting)
set_target_properties(mlvm_scripting PROPERTIES EXPORT_NAME scripting)
target_link_libraries(mlvm_scripting INTERFACE MLVM::ir MLVM::dialect Tourchstone::extens1bl)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/syntax/mlvm.tria")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/syntax/mlvm.tria" mlvm_grammar_source)
configure_file(syntax/grammar.hpp.in mlvm_syntax_grammar.hpp @ONLY)
mlvm_component(syntax syntax/module.cpp "${mlvm_repository}/cornerstone/Tria/tria.c")
target_compile_features(mlvm_syntax PRIVATE c_std_11 INTERFACE cxx_std_17)
target_include_directories(mlvm_syntax PRIVATE
  "${CMAKE_CURRENT_BINARY_DIR}" "${mlvm_repository}/cornerstone/Tria")
target_link_libraries(mlvm_syntax PUBLIC MLVM::dialect)

mlvm_component(mull backend/mull/pipeline.cpp backend/mull/scalar.cpp)
target_compile_features(mlvm_mull INTERFACE cxx_std_17)
target_include_directories(mlvm_mull SYSTEM PRIVATE "${mlvm_repository}/firestone/libdsl")
target_link_libraries(mlvm_mull PUBLIC MLVM::syntax)

if(MLVM_BUILD_CLI AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(mlvm_cli tools/mlvm.cpp)
  set_target_properties(mlvm_cli PROPERTIES OUTPUT_NAME mlvm CXX_EXTENSIONS OFF)
  target_compile_features(mlvm_cli PRIVATE cxx_std_20)
  target_link_libraries(mlvm_cli PRIVATE MLVM::scripting)
  file(RELATIVE_PATH mlvm_cli_libdir "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
  set_target_properties(mlvm_cli PROPERTIES INSTALL_RPATH "$ORIGIN/${mlvm_cli_libdir}"
    INSTALL_RPATH_USE_LINK_PATH ON)
  install(TARGETS mlvm_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
elseif(MLVM_BUILD_CLI)
  message(STATUS "Skipping the MLVM CLI: the file tools require Linux")
endif()

mlvm_component(superoptimizer optimization/superoptimizer.cpp)

mlvm_component(concurrency concurrency/ccs-model.c concurrency/plaid.cpp)
target_link_libraries(mlvm_concurrency PRIVATE Threads::Threads)

function(mlvm_shared_component component source)
  add_library("mlvm_${component}" SHARED "${source}")
  add_library("MLVM::${component}" ALIAS "mlvm_${component}")
  set_target_properties("mlvm_${component}" PROPERTIES EXPORT_NAME "${component}"
    CXX_EXTENSIONS OFF WINDOWS_EXPORT_ALL_SYMBOLS ON INSTALL_RPATH_USE_LINK_PATH ON)
  target_compile_features("mlvm_${component}" PRIVATE cxx_std_20)
  target_link_libraries("mlvm_${component}" PUBLIC MLVM::mlvm)
  if(APPLE)
    set_target_properties("mlvm_${component}" PROPERTIES INSTALL_RPATH "@loader_path")
  elseif(UNIX)
    set_target_properties("mlvm_${component}" PROPERTIES INSTALL_RPATH "$ORIGIN")
  endif()
  install(TARGETS "mlvm_${component}" EXPORT MLVMTargets
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endfunction()

mlvm_shared_component(interop_lifetimes interop/lifetimes.cpp)
target_link_libraries(mlvm_interop_lifetimes PRIVATE MLVM::concurrency)

if(MLVM_WITH_FFI_CAPABILITIES)
  if(NOT TARGET Tourchstone::dynload AND NOT TARGET Tourchstone::dyninvoke)
    find_package(Tourchstone CONFIG QUIET)
  endif()
  if(TARGET Tourchstone::dynload AND TARGET Tourchstone::dyninvoke)
    mlvm_shared_component(ffi_capabilities ffi/capabilities.cpp)
    target_link_libraries(mlvm_ffi_capabilities PRIVATE Tourchstone::dynload Tourchstone::dyninvoke
      Threads::Threads)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND
       CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$" AND
       CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
      include(CheckCXXSourceCompiles)
      check_cxx_source_compiles([=[
        struct Bases { void *text, *data, *function; };
        extern "C" void *_Unwind_Find_FDE(const void*, Bases*);
        int main()
        {
          Bases bases{};
          return _Unwind_Find_FDE(&bases, &bases) ? 0 : 1;
        }
      ]=] MLVM_HAVE_SYSTEM_UNWIND_FIND_FDE)
      if(MLVM_HAVE_SYSTEM_UNWIND_FIND_FDE)
        target_compile_definitions(mlvm_ffi_capabilities PRIVATE MLVM_FFI_ITANIUM_UNWIND=1)
        target_compile_options(mlvm_ffi_capabilities PRIVATE -fexceptions)
        target_link_libraries(mlvm_ffi_capabilities PRIVATE ${CMAKE_DL_LIBS})
        mlvm_shared_component(ffi_unwind_provider ffi/unwind_provider.cpp)
        target_compile_options(mlvm_ffi_unwind_provider PRIVATE -fexceptions -fasynchronous-unwind-tables)
      endif()
    endif()
  endif()
endif()

mlvm_component(graphics graphics/graphics.cpp graphics/millstone.c)
set(mlvm_millstone_headers "${mlvm_repository}/millstone/contracts")
if(NOT EXISTS "${mlvm_millstone_headers}/mulib-glx-raster.h")
  set(mlvm_millstone_headers "${mlvm_repository}/millstone/kernels")
endif()
target_include_directories(mlvm_graphics SYSTEM PRIVATE "${mlvm_millstone_headers}")
if(UNIX)
  target_link_libraries(mlvm_graphics PRIVATE m)
endif()

install(TARGETS mlvm mlvm_bekern mlvm_ilkern mlvm_ir mlvm_dialect mlvm_scripting mlvm_syntax mlvm_mull mlvm_superoptimizer
  mlvm_concurrency mlvm_graphics EXPORT MLVMTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES kernel.h catalog.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM)
install(FILES coverage.json capabilities.json DESTINATION ${CMAKE_INSTALL_DATADIR}/mlvm)
install(FILES syntax/mlvm.tria DESTINATION ${CMAKE_INSTALL_DATADIR}/mlvm/syntax)
install(FILES backend/native.h backend/native_modules.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/backend)
install(FILES backend/AMD64-C-ABI.md DESTINATION ${CMAKE_INSTALL_DATADIR}/mlvm/backend)
install(FILES graphics/graphics.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/graphics)
install(FILES dialect/sdk.hpp dialect/registry.h dialect/registry.hpp
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/dialect)
install(FILES syntax/module.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/syntax)
install(FILES ir/scalar.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/ir)
install(FILES backend/mull/pipeline.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/backend/mull)
install(DIRECTORY analyzer concurrency extcc ffi generator interop interp
  intrinsics ir memory optimization polyhedral runtime support transformer validator
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM
  FILES_MATCHING PATTERN "*.h")
install(FILES interop/extens1bl.hpp interop/lua_check.hpp interop/ccamr.hpp interop/mull.hpp interop/xtl.hpp
  interop/ccamr_dialect.hpp interop/xtl_dialect.hpp interop/script_dialect.hpp interop/shiba_amd64_abi.hpp
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/interop)
install(EXPORT MLVMTargets NAMESPACE MLVM::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/MLVM)
configure_package_config_file(cmake/MLVMConfig.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/MLVMConfig.cmake"
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/MLVM)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/MLVMConfig.cmake"
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/MLVM)

if((CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND BUILD_TESTING) OR NOVOSTONE_BUILD_TESTS)
  add_executable(mlvm_test_grammar syntax/grammar_test.c "${mlvm_repository}/cornerstone/Tria/tria.c")
  target_compile_features(mlvm_test_grammar PRIVATE c_std_11)
  target_include_directories(mlvm_test_grammar PRIVATE "${mlvm_repository}/cornerstone/Tria")
  add_test(NAME mlvm_grammar COMMAND mlvm_test_grammar "${CMAKE_CURRENT_SOURCE_DIR}/syntax/mlvm.tria")
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND AND EXISTS "${mlvm_repository}/.aux/sources-of-truth/langsys")
    add_test(NAME mlvm_catalog_reproducibility
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/catalog_gen.py" --check)
  endif()
  if(Python3_Interpreter_FOUND AND EXISTS "${mlvm_repository}/.aux/sources-of-truth/infobank/RISCV-Opdoes")
    add_test(NAME mlvm_rv64i_reproducibility
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/import_rv64i.py" --check)
  endif()
  file(GLOB_RECURSE mlvm_tests CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.c")
  foreach(source IN LISTS mlvm_tests)
    file(RELATIVE_PATH test_name "${CMAKE_CURRENT_SOURCE_DIR}/tests" "${source}")
    if(test_name STREQUAL "amd64_call_oracle.c" OR test_name STREQUAL "shiba_amd64_oracle.c")
      # This independent caller/callee must be linked with generated assembly.
      continue()
    endif()
    if(test_name MATCHES "^polyhedral/" AND NOT mlvm_enable_isl)
      message(STATUS "Skipping ${test_name}: ISL support is unavailable or disabled")
      continue()
    endif()
    set(is_polyhedral FALSE)
    if(test_name MATCHES "^polyhedral/")
      set(is_polyhedral TRUE)
    endif()
    string(REPLACE "/" "_" test_name "${test_name}")
    string(REGEX REPLACE "\\.c$" "" test_name "${test_name}")
    add_executable("mlvm_test_${test_name}" "${source}")
    target_link_libraries("mlvm_test_${test_name}" PRIVATE MLVM::mlvm)
    # These C tests use assert() for setup as well as result checks.
    if(MSVC)
      target_compile_options("mlvm_test_${test_name}" PRIVATE /UNDEBUG)
    else()
      target_compile_options("mlvm_test_${test_name}" PRIVATE -UNDEBUG)
    endif()
    if(is_polyhedral)
      target_link_libraries("mlvm_test_${test_name}" PRIVATE PkgConfig::MLVM_ISL)
    endif()
    if(test_name MATCHES "^(ccs|plaid)_test$")
      target_link_libraries("mlvm_test_${test_name}" PRIVATE MLVM::concurrency)
    endif()
    if(test_name MATCHES "^(interp_operations_test|catalog_c_dispatch_test)$")
      target_link_libraries("mlvm_test_${test_name}" PRIVATE MLVM::ilkern)
    endif()
    add_test(NAME "mlvm_${test_name}" COMMAND "mlvm_test_${test_name}")
    if(test_name STREQUAL "plaid_test")
      set_tests_properties("mlvm_${test_name}" PROPERTIES TIMEOUT 20)
    endif()
  endforeach()
  function(mlvm_cpp_test name library)
    add_executable("mlvm_test_${name}" "tests/${name}_test.cpp")
    target_compile_features("mlvm_test_${name}" PRIVATE cxx_std_20)
    target_link_libraries("mlvm_test_${name}" PRIVATE "MLVM::${library}")
    if(MSVC)
      target_compile_options("mlvm_test_${name}" PRIVATE /UNDEBUG)
    else()
      target_compile_options("mlvm_test_${name}" PRIVATE -UNDEBUG)
    endif()
    add_test(NAME "mlvm_${name}" COMMAND "mlvm_test_${name}" ${ARGN})
  endfunction()

  mlvm_cpp_test(dialect_sdk mlvm)
  mlvm_cpp_test(dialect_registry dialect)
  mlvm_cpp_test(syntax_module syntax)
  target_include_directories(mlvm_test_dialect_sdk PRIVATE "${mlvm_repository}/firestone")

  add_executable(mlvm_test_ilkern tests/ilkern_test.cpp)
  target_compile_features(mlvm_test_ilkern PRIVATE cxx_std_20)
  target_link_libraries(mlvm_test_ilkern PRIVATE MLVM::ilkern)
  if(mlvm_enable_isl)
    target_compile_definitions(mlvm_test_ilkern PRIVATE MLVM_HAVE_ISL)
  endif()
  if(mlvm_enable_sandstone)
    target_compile_definitions(mlvm_test_ilkern PRIVATE MLVM_HAVE_SANDSTONE)
  endif()
  add_test(NAME mlvm_ilkern COMMAND mlvm_test_ilkern)

  add_executable(mlvm_test_bekern tests/bekern_test.cpp)
  target_compile_features(mlvm_test_bekern PRIVATE cxx_std_20)
  target_link_libraries(mlvm_test_bekern PRIVATE MLVM::bekern)
  if(mlvm_enable_sandstone)
    target_compile_definitions(mlvm_test_bekern PRIVATE MLVM_HAVE_SANDSTONE)
  endif()
  add_test(NAME mlvm_bekern COMMAND mlvm_test_bekern)
  mlvm_cpp_test(regalloc_schedule bekern)
  mlvm_cpp_test(amd64_abi bekern)
  mlvm_cpp_test(amd64_aggregate_abi bekern)
  mlvm_cpp_test(amd64_call_emit bekern)
  option(MLVM_TEST_SHIBA_AMD64_ABI "Exercise checked Shiba30 C23 types through the AMD64 ABI adapter" OFF)
  if(MLVM_TEST_SHIBA_AMD64_ABI)
    if(NOT TARGET Shiba30::shiba30)
      find_package(Shiba30 CONFIG REQUIRED)
    endif()
    mlvm_cpp_test(shiba_amd64_abi bekern)
    target_link_libraries(mlvm_test_shiba_amd64_abi PRIVATE Shiba30::shiba30)
    if(Python3_Interpreter_FOUND AND NOT CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
        AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
      add_test(NAME mlvm_shiba_amd64_oracle
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/amd64_call_oracle.py"
          "$<TARGET_FILE:mlvm_test_shiba_amd64_abi>" "${CMAKE_C_COMPILER}"
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/shiba_amd64_oracle.c")
    endif()
  endif()
  if(Python3_Interpreter_FOUND AND NOT CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
      AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    add_test(NAME mlvm_amd64_call_oracle
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/amd64_call_oracle.py"
        "$<TARGET_FILE:mlvm_test_amd64_call_emit>" "${CMAKE_C_COMPILER}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/amd64_call_oracle.c")
  endif()

  mlvm_cpp_test(ir ir)
  mlvm_cpp_test(interop_ccamr ir)
  target_link_libraries(mlvm_test_interop_ccamr PRIVATE MLVM::syntax)
  target_include_directories(mlvm_test_interop_ccamr SYSTEM PRIVATE "${mlvm_repository}/headstone/CCAMR/include")
  mlvm_cpp_test(interop_mull ir)
  target_include_directories(mlvm_test_interop_mull SYSTEM PRIVATE "${mlvm_repository}/firestone/libdsl")
  mlvm_cpp_test(interop_script scripting)
  mlvm_cpp_test(interop_lifetimes interop_lifetimes)
  set_tests_properties(mlvm_interop_lifetimes PROPERTIES TIMEOUT 20)
  target_link_libraries(mlvm_test_interop_script PRIVATE MLVM::syntax)
  add_executable(mlvm_test_mull_pipeline tests/mull_pipeline_test.cpp)
  target_compile_features(mlvm_test_mull_pipeline PRIVATE cxx_std_20)
  target_link_libraries(mlvm_test_mull_pipeline PRIVATE MLVM::mull)
  add_test(NAME mlvm_mull_pipeline COMMAND mlvm_test_mull_pipeline "${mlvm_repository}/firestone/libdsl")
  if(TARGET mull-mu3ac-cpp AND NOT CMAKE_CROSSCOMPILING)
    add_test(NAME mlvm_mull_pipeline_native COMMAND "${CMAKE_COMMAND}"
      "-DEMITTER=$<TARGET_FILE:mlvm_test_mull_pipeline>" "-DCXX=${CMAKE_CXX_COMPILER}"
      "-DLIBDSL_ROOT=${mlvm_repository}/firestone/libdsl"
      "-DRUNTIME=$<TARGET_FILE:mull-mu3ac-cpp>"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/mull-pipeline/$<CONFIG>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/mull_pipeline_native.cmake")
  endif()
  mlvm_cpp_test(pass_manager mlvm)
  mlvm_cpp_test(optimization_safety ilkern)
  mlvm_cpp_test(catalog_backend_frontend ilkern)
  mlvm_cpp_test(catalog_services ilkern)
  mlvm_cpp_test(ffi_va_lifetime ilkern)
  set_tests_properties(mlvm_ffi_va_lifetime PROPERTIES SKIP_RETURN_CODE 77)
  if(mlvm_enable_isl)
    mlvm_cpp_test(catalog_ir_operations ilkern)
    target_compile_definitions(mlvm_test_catalog_ir_operations PRIVATE MLVM_TEST_WITH_ISL)
    target_link_libraries(mlvm_test_catalog_ir_operations PRIVATE PkgConfig::MLVM_ISL)
  else()
    mlvm_cpp_test(catalog_ir_operations ilkern --without-isl)
  endif()
  if(TARGET MLVM::ffi_capabilities)
    mlvm_cpp_test(ffi_capabilities ffi_capabilities)
    target_link_libraries(mlvm_test_ffi_capabilities PRIVATE Tourchstone::dynload Tourchstone::dyninvoke)
    set_tests_properties(mlvm_ffi_capabilities PROPERTIES SKIP_RETURN_CODE 77)
    mlvm_cpp_test(ffi_runtime_closure ffi_capabilities)
    target_link_libraries(mlvm_test_ffi_runtime_closure PRIVATE Tourchstone::dyninvoke Threads::Threads)
    set_tests_properties(mlvm_ffi_runtime_closure PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
    if(TARGET MLVM::ffi_unwind_provider)
      add_library(mlvm_test_ffi_unwind_decoy SHARED tests/ffi_unwind_decoy.cpp)
      target_compile_features(mlvm_test_ffi_unwind_decoy PRIVATE cxx_std_20)
      target_compile_options(mlvm_test_ffi_unwind_decoy PRIVATE -fexceptions -fasynchronous-unwind-tables)
      target_link_libraries(mlvm_test_ffi_unwind_decoy PRIVATE MLVM::mlvm)
      mlvm_cpp_test(ffi_unwind ffi_capabilities
        $<TARGET_FILE:mlvm_ffi_unwind_provider> $<TARGET_FILE:mlvm_test_ffi_unwind_decoy>)
      target_compile_options(mlvm_test_ffi_unwind PRIVATE -fexceptions)
      target_link_libraries(mlvm_test_ffi_unwind PRIVATE Tourchstone::dynload ${CMAKE_DL_LIBS})
      add_dependencies(mlvm_test_ffi_unwind mlvm_ffi_unwind_provider mlvm_test_ffi_unwind_decoy)
      set_tests_properties(mlvm_ffi_unwind PROPERTIES TIMEOUT 20)
    endif()
  endif()
  mlvm_cpp_test(graphics graphics)
  mlvm_cpp_test(superoptimizer superoptimizer)
  mlvm_cpp_test(pgo ilkern)
  mlvm_cpp_test(pgo_train ilkern)
  mlvm_cpp_test(pgo_native ilkern)
  mlvm_cpp_test(pgo_pipeline ilkern)
  if(mlvm_enable_sandstone)
    target_compile_definitions(mlvm_test_pgo_pipeline PRIVATE MLVM_HAVE_SANDSTONE)
  endif()
  target_link_libraries(mlvm_test_superoptimizer PRIVATE MLVM::ilkern)

  add_executable(mlvm_graphics_render examples/graphics_render.cpp)
  target_compile_features(mlvm_graphics_render PRIVATE cxx_std_20)
  target_link_libraries(mlvm_graphics_render PRIVATE MLVM::graphics)
  add_test(NAME mlvm_graphics_reference COMMAND "${CMAKE_COMMAND}"
    "-DGRAPHICS_RENDER=$<TARGET_FILE:mlvm_graphics_render>"
    "-DOUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/graphics-reference/$<CONFIG>"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/graphics_reference.cmake")

  add_executable(mlvm_sexpr_compile examples/sexpr_compile.cpp)
  target_compile_features(mlvm_sexpr_compile PRIVATE cxx_std_20)
  target_include_directories(mlvm_sexpr_compile SYSTEM PRIVATE
    "${mlvm_repository}/firestone/libdsl")
  if(TARGET mlvm_cli)
    if(Python3_Interpreter_FOUND AND NOT CMAKE_CROSSCOMPILING)
      add_test(NAME mlvm_ccamr_cli COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.py" ccamr "$<TARGET_FILE:mlvm_cli>")
      add_test(NAME mlvm_extens1bl_cli COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.py" script "$<TARGET_FILE:mlvm_cli>")
    endif()
    add_test(NAME mlvm_libdsl_ccamr COMMAND "${CMAKE_COMMAND}"
      "-DFRONTEND=$<TARGET_FILE:mlvm_sexpr_compile>" "-DCLI=$<TARGET_FILE:mlvm_cli>"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/libdsl-ccamr/$<CONFIG>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/arithmetic.cmake")
  endif()
  if(TARGET vmweave-cli)
    set(mlvm_vmweave "$<TARGET_FILE:vmweave-cli>")
  else()
    set(mlvm_vmweave "${MLVM_VMWEAVE}")
  endif()
  if(mlvm_vmweave AND NOT CMAKE_CROSSCOMPILING)
    add_test(NAME mlvm_libdsl_vmweave COMMAND "${CMAKE_COMMAND}"
      "-DFRONTEND=$<TARGET_FILE:mlvm_sexpr_compile>"
      "-DVMWEAVE=${mlvm_vmweave}" "-DCC=${CMAKE_C_COMPILER}"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/libdsl-vmweave/$<CONFIG>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/arithmetic.cmake")
    if(TARGET mlvm_cli AND Python3_Interpreter_FOUND)
      add_test(NAME mlvm_arithmetic_differential COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/arithmetic_differential.py"
        "$<TARGET_FILE:mlvm_sexpr_compile>" "$<TARGET_FILE:mlvm_cli>"
        "${mlvm_vmweave}" "${CMAKE_C_COMPILER}" "${CMAKE_CURRENT_SOURCE_DIR}/examples")
    endif()
  endif()

  if(mlvm_enable_sandstone AND NOT CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
      AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    add_executable(mlvm_emit_amd64 examples/emit_amd64.c)
    target_link_libraries(mlvm_emit_amd64 PRIVATE MLVM::bekern)
    add_test(NAME mlvm_amd64_elf_run COMMAND "${CMAKE_COMMAND}"
      "-DEMITTER=$<TARGET_FILE:mlvm_emit_amd64>" "-DCC=${CMAKE_C_COMPILER}"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/amd64-elf/$<CONFIG>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/amd64_elf.cmake")

    add_executable(mlvm_pgo_amd64 examples/pgo_amd64.cpp)
    target_compile_features(mlvm_pgo_amd64 PRIVATE cxx_std_20)
    target_link_libraries(mlvm_pgo_amd64 PRIVATE MLVM::ilkern)
    add_test(NAME mlvm_pgo_amd64_run COMMAND "${CMAKE_COMMAND}"
      "-DEMITTER=$<TARGET_FILE:mlvm_pgo_amd64>"
      "-DCC=${CMAKE_C_COMPILER}"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/pgo-amd64/$<CONFIG>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/pgo_amd64.cmake")
  endif()

  if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND NOT CMAKE_CROSSCOMPILING)
    configure_file(cmake/TestInstall.cmake.in TestInstall.cmake @ONLY)
    add_test(NAME mlvm_install_consumer
      COMMAND "${CMAKE_COMMAND}" "-Dconfig=$<CONFIG>"
        -P "${CMAKE_CURRENT_BINARY_DIR}/TestInstall.cmake")
  endif()
endif()

include(interop/provider.cmake)
if(MLVM_WITH_INTEROP_PLUGINS)
  # SequentIR can consume MLVM, so a parent may add it after this directory.
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL mlvm_configure_interop_plugins)
else()
  mlvm_add_disabled_interop_plugin_test()
endif()
