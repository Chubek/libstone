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
set(mlvm_cli_default OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(mlvm_cli_default ON)
endif()
option(MLVM_BUILD_CLI "Build the MLVM project and IR command-line tool (Linux)" ${mlvm_cli_default})
set(MLVM_XTLSH "" CACHE FILEPATH "Optional headstone/Xtl shell for MLVM integration tests")
set(MLVM_ILDUMP "" CACHE FILEPATH "Optional headstone/Xtl IL dumper for MLVM integration tests")
set(MLVM_VMWEAVE "" CACHE FILEPATH "Optional Limestone vmweave-cli for MLVM integration tests")
if(MLVM_WITH_ISL)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(MLVM_ISL QUIET IMPORTED_TARGET isl)
  endif()
endif()

add_library(mlvm INTERFACE)
add_library(MLVM::mlvm ALIAS mlvm)
target_compile_features(mlvm INTERFACE c_std_11)
target_include_directories(mlvm INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

add_library(mlvm_bekern STATIC
  bekern/bekern.cpp
  bekern/architecture.cpp
  bekern/binary_formats.cpp
  bekern/codegen.cpp
  bekern/isel.cpp
  bekern/layout.cpp
  bekern/peephole.cpp
  bekern/regalloc.cpp
  bekern/schedule.cpp)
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
  ilkern/ilkern.cpp
  ilkern/core.cpp
  ilkern/analysis.cpp
  ilkern/optimization.cpp
  ilkern/lowering.cpp
  ilkern/compute.cpp
  ilkern/dialects.cpp
  ilkern/frontend.cpp
  ilkern/lua.cpp
  optimization/pgo.cpp
  optimization/pgo_train.cpp
  optimization/pgo_native.cpp
  optimization/pgo_pipeline.cpp)
add_library(MLVM::ilkern ALIAS mlvm_ilkern)
set_target_properties(mlvm_ilkern PROPERTIES EXPORT_NAME ilkern
  CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)
target_compile_features(mlvm_ilkern PRIVATE cxx_std_20)
target_link_libraries(mlvm_ilkern PUBLIC MLVM::mlvm PRIVATE MLVM::bekern)
if(mlvm_enable_sandstone)
  target_compile_definitions(mlvm_ilkern PRIVATE MLVM_HAVE_SANDSTONE)
endif()
set(mlvm_enable_isl OFF)
if(MLVM_WITH_ISL AND MLVM_ISL_FOUND)
  set(mlvm_enable_isl ON)
  target_sources(mlvm_ilkern PRIVATE ilkern/isl.cpp)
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
  add_executable(mlvm_cli tools/mlvm.cpp tools/xtl_project.cpp)
  set_target_properties(mlvm_cli PROPERTIES OUTPUT_NAME mlvm CXX_EXTENSIONS OFF)
  target_compile_features(mlvm_cli PRIVATE cxx_std_20)
  target_link_libraries(mlvm_cli PRIVATE MLVM::ir)
  install(TARGETS mlvm_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
elseif(MLVM_BUILD_CLI)
  message(STATUS "Skipping the MLVM CLI: the project tools require Linux")
endif()

mlvm_component(superoptimizer optimization/superoptimizer.cpp)

mlvm_component(concurrency concurrency/ccs-model.c concurrency/plaid.cpp)
target_link_libraries(mlvm_concurrency PRIVATE Threads::Threads)

mlvm_component(graphics graphics/graphics.cpp graphics/millstone.c)
set(mlvm_millstone_headers "${mlvm_repository}/millstone/contracts")
if(NOT EXISTS "${mlvm_millstone_headers}/mulib-glx-raster.h")
  set(mlvm_millstone_headers "${mlvm_repository}/millstone/kernels")
endif()
target_include_directories(mlvm_graphics SYSTEM PRIVATE "${mlvm_millstone_headers}")
if(UNIX)
  target_link_libraries(mlvm_graphics PRIVATE m)
endif()

install(TARGETS mlvm mlvm_bekern mlvm_ilkern mlvm_ir mlvm_dialect mlvm_syntax mlvm_mull mlvm_superoptimizer
  mlvm_concurrency mlvm_graphics EXPORT MLVMTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES kernel.h catalog.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM)
install(FILES coverage.json capabilities.json DESTINATION ${CMAKE_INSTALL_DATADIR}/mlvm)
install(FILES syntax/mlvm.tria DESTINATION ${CMAKE_INSTALL_DATADIR}/mlvm/syntax)
install(FILES ilkern/ilkern.h ilkern/modules.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/ilkern)
install(FILES bekern/bekern.h bekern/modules.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/bekern)
install(FILES graphics/graphics.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/graphics)
install(FILES dialect/sdk.hpp dialect/registry.h dialect/registry.hpp
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/dialect)
install(FILES syntax/module.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/syntax)
install(FILES backend/mull/pipeline.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM/backend/mull)
install(DIRECTORY analyzer concurrency extcc ffi generator interop interp
  intrinsics ir memory optimization polyhedral runtime support transformer validator
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/MLVM
  FILES_MATCHING PATTERN "*.h")
install(FILES interop/lua_check.hpp interop/ccamr.hpp interop/mull.hpp interop/xtl.hpp
  interop/ccamr_dialect.hpp interop/xtl_dialect.hpp interop/script_dialect.hpp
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
    add_test(NAME "mlvm_${name}" COMMAND "mlvm_test_${name}")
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

  mlvm_cpp_test(ir ir)
  mlvm_cpp_test(interop_ccamr ir)
  target_link_libraries(mlvm_test_interop_ccamr PRIVATE MLVM::syntax)
  target_include_directories(mlvm_test_interop_ccamr SYSTEM PRIVATE "${mlvm_repository}/headstone/CCAMR/include")
  mlvm_cpp_test(interop_mull ir)
  target_include_directories(mlvm_test_interop_mull SYSTEM PRIVATE "${mlvm_repository}/firestone/libdsl")
  if(NOT TARGET Xtl::xtl)
    find_package(Xtl CONFIG QUIET)
  endif()
  if(TARGET Xtl::xtl)
    mlvm_cpp_test(interop_xtl ir)
    target_link_libraries(mlvm_test_interop_xtl PRIVATE MLVM::syntax Xtl::xtl)
  endif()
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
    endif()
    add_test(NAME mlvm_libdsl_ccamr COMMAND "${CMAKE_COMMAND}"
      "-DFRONTEND=$<TARGET_FILE:mlvm_sexpr_compile>" "-DCLI=$<TARGET_FILE:mlvm_cli>"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/libdsl-ccamr/$<CONFIG>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/arithmetic.cmake")
    if(TARGET xtlsh AND TARGET ildump)
      set(mlvm_xtlsh "$<TARGET_FILE:xtlsh>")
      set(mlvm_ildump "$<TARGET_FILE:ildump>")
    else()
      set(mlvm_xtlsh "${MLVM_XTLSH}")
      set(mlvm_ildump "${MLVM_ILDUMP}")
    endif()
    if(Python3_Interpreter_FOUND AND mlvm_xtlsh AND mlvm_ildump AND NOT CMAKE_CROSSCOMPILING)
      add_test(NAME mlvm_xtl_project COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_test.py" xtl "$<TARGET_FILE:mlvm_cli>"
        "${mlvm_xtlsh}" "${mlvm_ildump}")
    endif()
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
