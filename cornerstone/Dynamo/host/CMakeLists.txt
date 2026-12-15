cmake_minimum_required(VERSION 3.20)
project(Dynamo LANGUAGES C CXX)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_CURRENT_BINARY_DIR)
  message(FATAL_ERROR "Configure Dynamo in a separate build directory with cmake -B")
endif()

include(../../../cmake/LibstoneBuild.cmake)
option(DYNAMO_BUILD_TESTS "Build Dynamo tests" "${LIBSTONE_BUILD_TESTS}")
option(DYNAMO_BUILD_TOOLS "Build Dynamo command-line tools" "${LIBSTONE_BUILD_TOOLS}")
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
    set(BLACKSTONE_BUILD_TESTS OFF)
    set(BLACKSTONE_BUILD_TOOLS OFF)
    add_subdirectory(../../../blackstone blackstone EXCLUDE_FROM_ALL)
  endfunction()
  add_dynamo_blackstone()
endif()

if(NOT TARGET Sandstone::ObjChain)
  function(add_dynamo_objchain)
    set(OBJCHAIN_BUILD_TESTS OFF)
    add_subdirectory(../../../sandstone/objchain objchain EXCLUDE_FROM_ALL)
  endfunction()
  add_dynamo_objchain()
endif()

add_library(ldynamo STATIC
  src/embed.cpp
  src/ccamr_ingest.cpp
  src/documentation.cpp
  src/emit_c11.cpp
  src/facet.cpp
  src/ldynamo.cpp
  src/invariants.cpp
  src/lua_invariant.cpp
  src/model.cpp
  src/native_x86_64.cpp
  src/register_vm.cpp
  src/register_vm_bytecode.cpp
  src/register_vm_lift.cpp
  src/register_vm_program.cpp
  src/stack_vm_bytecode.cpp
  src/ssa_bitvectors.cpp
  src/ssa_compare.cpp
  src/ssa_evaluate.cpp
  src/ssa_parse.cpp
  src/ssa_loop_rewrite.cpp
  src/ssa_rewrite.cpp
  src/ssa_verify.cpp
  src/stack_vm.cpp
  src/stack_vm_program.cpp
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
target_link_libraries(ldynamo PRIVATE Headstone::CCAMR PkgConfig::JsonCpp blackstone Sandstone::ObjChain)

if(DYNAMO_BUILD_TOOLS OR DYNAMO_BUILD_TESTS)
  add_executable(dynamo-host src/main.cpp)
  target_link_libraries(dynamo-host PRIVATE ldynamo PkgConfig::JsonCpp)

  # W1: standalone `dynamo semantic <FILE.sem.json>` tool reaching the canonical
  # semantic model. Header-only deps (semantic.hpp + semantic_ext.hpp); no link libs.
  add_executable(dynamo-semantic src/semantic_tool.cpp)
  target_include_directories(dynamo-semantic PRIVATE include)
  target_compile_features(dynamo-semantic PRIVATE cxx_std_20)

  # Whole-project facet execution (`dynamo execute`): discovers a project, loads
  # its models/contracts, and runs the real analysis/rewrite/proof/synthesis/
  # lowering stages. Header-only; prints a deterministic dynamo.facet-execution/v1
  # report and exits non-zero unless the execution completes.
  add_executable(dynamo-execute-project src/execute_project_tool.cpp)
  target_include_directories(dynamo-execute-project PRIVATE include)
  target_compile_features(dynamo-execute-project PRIVATE cxx_std_20)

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
    DEPENDS dynamo-host dynamo-semantic dynamo-execute-project dynamo-init dynamo-validate
    VERBATIM
  )
endif()

if(DYNAMO_BUILD_TESTS)
  enable_testing()
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_executable(dynamo-embed-test tests/embed_test.c)
  target_link_libraries(dynamo-embed-test PRIVATE ldynamo)
  set_target_properties(dynamo-embed-test PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES)
  add_test(NAME dynamo.embed COMMAND dynamo-embed-test)
  set(linear_example "${CMAKE_CURRENT_SOURCE_DIR}/../examples/01-linear-3ac")

  set(graphical_example "${CMAKE_CURRENT_SOURCE_DIR}/../examples/02-graphical-ssa")
  set(stack_example "${CMAKE_CURRENT_SOURCE_DIR}/../examples/03-stack-vm")
  set(register_example "${CMAKE_CURRENT_SOURCE_DIR}/../examples/04-register-vm-lifting")
  set(tree_example "${CMAKE_CURRENT_SOURCE_DIR}/../examples/05-tree-dialect-interop")
  set(dynamo_driver "$<TARGET_FILE_DIR:dynamo-host>/dynamo")
  add_test(NAME dynamo.manifest-valijson
    COMMAND "${Python3_EXECUTABLE}" -S
            "${CMAKE_CURRENT_SOURCE_DIR}/../driver/tests/manifest-valijson.py"
            "${dynamo_driver}" "$<TARGET_FILE:dynamo-validate>"
            "${linear_example}/Dynamo.toml")

  add_executable(dynamo-e2e-test tests/e2e_test.cpp)
  target_link_libraries(dynamo-e2e-test PRIVATE ldynamo PkgConfig::JsonCpp)
  add_test(NAME dynamo.e2e COMMAND dynamo-e2e-test "${linear_example}")

  add_executable(dynamo-documentation-test tests/documentation_test.cpp)
  target_link_libraries(dynamo-documentation-test PRIVATE ldynamo)
  add_test(NAME dynamo.documentation COMMAND dynamo-documentation-test)

  add_executable(dynamo-ccamr-ingest-test tests/ccamr_ingest_test.cpp)
  target_include_directories(dynamo-ccamr-ingest-test PRIVATE src)
  target_link_libraries(dynamo-ccamr-ingest-test PRIVATE ldynamo Headstone::CCAMR)
  add_test(NAME dynamo.ccamr-ingest COMMAND dynamo-ccamr-ingest-test "${linear_example}/facets")

  add_executable(dynamo-model-test tests/model_test.cpp)
  target_link_libraries(dynamo-model-test PRIVATE ldynamo)
  add_test(NAME dynamo.model COMMAND dynamo-model-test "${linear_example}" "${tree_example}")

  add_executable(dynamo-graph-model-test tests/graph_model_test.cpp)
  target_link_libraries(dynamo-graph-model-test PRIVATE ldynamo)
  add_test(NAME dynamo.graph-model COMMAND dynamo-graph-model-test "${graphical_example}")

  add_executable(dynamo-stack-vm-test tests/stack_vm_test.cpp)
  target_link_libraries(dynamo-stack-vm-test PRIVATE ldynamo)
  add_test(NAME dynamo.stack-vm COMMAND dynamo-stack-vm-test "${stack_example}")

  set(stack_memory_example "${CMAKE_CURRENT_SOURCE_DIR}/../examples/08-stack-memory-calls")
  add_executable(dynamo-stack-memory-calls-test tests/stack_vm_memory_calls_test.cpp)
  target_link_libraries(dynamo-stack-memory-calls-test PRIVATE ldynamo)
  add_test(NAME dynamo.stack-memory-calls COMMAND dynamo-stack-memory-calls-test "${stack_memory_example}")
  add_test(NAME dynamo.stack-memory-calls-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/stack_vm_memory_calls_cli.py"
            "${dynamo_driver}" "${stack_memory_example}"
  )

  add_executable(dynamo-stack-bytecode-test tests/stack_vm_bytecode_test.cpp)
  target_link_libraries(dynamo-stack-bytecode-test PRIVATE ldynamo)
  add_test(NAME dynamo.stack-bytecode COMMAND dynamo-stack-bytecode-test "${stack_example}")

  add_test(NAME dynamo.stack-bytecode-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/stack_vm_bytecode_cli.py"
            "${dynamo_driver}" "${stack_example}"
  )

  add_executable(dynamo-register-vm-test tests/register_vm_test.cpp)
  target_link_libraries(dynamo-register-vm-test PRIVATE ldynamo)
  add_test(NAME dynamo.register-vm COMMAND dynamo-register-vm-test "${register_example}")

  set(memory_call_example "${CMAKE_CURRENT_SOURCE_DIR}/../examples/07-register-memory-calls")
  add_executable(dynamo-register-memory-calls-test tests/register_vm_memory_calls_test.cpp)
  target_link_libraries(dynamo-register-memory-calls-test PRIVATE ldynamo)
  add_test(NAME dynamo.register-memory-calls COMMAND dynamo-register-memory-calls-test "${memory_call_example}")
  add_test(NAME dynamo.register-memory-calls-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/register_vm_memory_calls_cli.py"
            "${dynamo_driver}" "${memory_call_example}"
  )

  add_executable(dynamo-invariants-test tests/invariants_test.cpp)
  target_link_libraries(dynamo-invariants-test PRIVATE ldynamo)
  add_test(NAME dynamo.invariants COMMAND dynamo-invariants-test "${graphical_example}")

  add_test(NAME dynamo.invariants-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/invariants_cli.py"
            "${dynamo_driver}" "${graphical_example}"
  )

  add_executable(dynamo-lua-invariants-test tests/lua_invariants_test.cpp)
  target_link_libraries(dynamo-lua-invariants-test PRIVATE ldynamo)
  add_test(NAME dynamo.lua-invariants COMMAND dynamo-lua-invariants-test "${graphical_example}")
  set_tests_properties(dynamo.lua-invariants PROPERTIES TIMEOUT 10)

  add_test(NAME dynamo.lua-invariants-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/lua_invariants_cli.py"
            "${dynamo_driver}" "${graphical_example}"
  )

  add_executable(dynamo-register-vm-lift-test tests/register_vm_lift_test.cpp)
  target_link_libraries(dynamo-register-vm-lift-test PRIVATE ldynamo)
  add_test(NAME dynamo.register-vm-lift COMMAND dynamo-register-vm-lift-test "${register_example}")

  add_executable(dynamo-register-bytecode-test tests/register_vm_bytecode_test.cpp)
  target_link_libraries(dynamo-register-bytecode-test PRIVATE ldynamo)
  add_test(NAME dynamo.register-bytecode COMMAND dynamo-register-bytecode-test "${register_example}")

  add_test(NAME dynamo.register-bytecode-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/register_vm_bytecode_cli.py"
            "${dynamo_driver}" "${register_example}"
  )

  add_executable(dynamo-ssa-test tests/ssa_test.cpp)
  target_link_libraries(dynamo-ssa-test PRIVATE ldynamo)
  add_test(NAME dynamo.ssa COMMAND dynamo-ssa-test "${graphical_example}")

  add_executable(dynamo-ssa-compare-test tests/ssa_compare_test.cpp)
  target_link_libraries(dynamo-ssa-compare-test PRIVATE ldynamo)
  add_test(NAME dynamo.ssa-compare COMMAND dynamo-ssa-compare-test)
  set_tests_properties(dynamo.ssa-compare PROPERTIES TIMEOUT 20)

  add_executable(dynamo-ssa-rewrite-test tests/ssa_rewrite_test.cpp)
  target_link_libraries(dynamo-ssa-rewrite-test PRIVATE ldynamo)
  add_test(NAME dynamo.ssa-rewrite COMMAND dynamo-ssa-rewrite-test "${graphical_example}")
  set_tests_properties(dynamo.ssa-rewrite PROPERTIES TIMEOUT 30)

  add_executable(dynamo-ssa-loop-rewrite-test tests/ssa_loop_rewrite_test.cpp)
  target_link_libraries(dynamo-ssa-loop-rewrite-test PRIVATE ldynamo)
  add_test(NAME dynamo.ssa-loop-rewrite COMMAND dynamo-ssa-loop-rewrite-test "${graphical_example}")
  set_tests_properties(dynamo.ssa-loop-rewrite PROPERTIES TIMEOUT 30)

  add_executable(dynamo-ssa-evaluate-test tests/ssa_evaluate_test.cpp)
  target_link_libraries(dynamo-ssa-evaluate-test PRIVATE ldynamo)
  add_test(NAME dynamo.ssa-evaluate COMMAND dynamo-ssa-evaluate-test)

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
            "${dynamo_driver}" "${CMAKE_C_COMPILER}"
            "${linear_example}" "${CMAKE_CURRENT_BINARY_DIR}"
  )
  add_test(NAME dynamo.builder
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/builder_compile.py"
            "${dynamo_driver}" "${CMAKE_C_COMPILER}" "${linear_example}"
  )
  add_test(NAME dynamo.program
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/program_compile.py"
            "${dynamo_driver}" "${CMAKE_C_COMPILER}" "${linear_example}"
  )
  add_test(NAME dynamo.verify-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/verify_cli.py"
            "${dynamo_driver}" "${graphical_example}"
  )
  add_test(NAME dynamo.workflow-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/workflow_cli.py"
            "${dynamo_driver}" "${linear_example}"
  )
  add_test(NAME dynamo.bench-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/bench_cli.py"
            "${dynamo_driver}"
  )
  add_test(NAME dynamo.ssa-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/ssa_cli.py"
            "${dynamo_driver}" "${graphical_example}"
  )
  add_test(NAME dynamo.ssa-compare-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/ssa_compare_cli.py"
            "${dynamo_driver}" "${graphical_example}"
  )
  add_test(NAME dynamo.vm-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/vm_cli.py"
            "${dynamo_driver}" "${stack_example}" "${register_example}"
  )
  add_test(NAME dynamo.register-lift-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/register_vm_lift_cli.py"
            "${dynamo_driver}" "${register_example}"
  )
  add_executable(dynamo-native-x86-64-test tests/native_x86_64_test.cpp)
  target_link_libraries(dynamo-native-x86-64-test PRIVATE ldynamo Sandstone::ObjChain)
  add_test(NAME dynamo.native-x86-64
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_x86_64_test.py"
            "$<TARGET_FILE:dynamo-native-x86-64-test>"
            "${memory_call_example}/facets/ir.cellvm.lua"
            "${CMAKE_C_COMPILER}" "${CMAKE_CURRENT_BINARY_DIR}")
  set_tests_properties(dynamo.native-x86-64 PROPERTIES SKIP_RETURN_CODE 77)
  add_executable(dynamo-ssa-synthesis-test tests/ssa_synthesis_test.cpp)
  target_link_libraries(dynamo-ssa-synthesis-test PRIVATE ldynamo)
  add_test(NAME dynamo.ssa-synthesis COMMAND dynamo-ssa-synthesis-test)

  add_executable(dynamo-facet-callback-test tests/facet_callback_test.cpp)
  target_link_libraries(dynamo-facet-callback-test PRIVATE ldynamo)
  add_test(NAME dynamo.facet-callback COMMAND dynamo-facet-callback-test)
  add_test(NAME dynamo.facet-callback-cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/facet_callback_cli.py"
            "${dynamo_driver}" "$<TARGET_FILE:dynamo-host>"
            "$<TARGET_FILE:dynamo-validate>" "${linear_example}")
  add_test(NAME dynamo.legacy-input-boundaries
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/legacy_input_boundaries.py"
            "$<TARGET_FILE:dynamo-host>" "${dynamo_driver}"
            "$<TARGET_FILE:dynamo-validate>" "${CMAKE_CURRENT_SOURCE_DIR}/../examples")
  set_tests_properties(dynamo.legacy-input-boundaries PROPERTIES TIMEOUT 120)
  add_executable(dynamo-dialect-acceptance-test tests/dialect_acceptance_test.cpp)
  target_link_libraries(dynamo-dialect-acceptance-test PRIVATE ldynamo)
  add_test(NAME dynamo.dialect-acceptance
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/dialect_acceptance.py"
            "$<TARGET_FILE:dynamo-dialect-acceptance-test>"
            "${CMAKE_C_COMPILER}" "${CMAKE_CURRENT_BINARY_DIR}")
  include(cmake/dynamo_agents.cmake)
  include(cmake/dynamo_completion.cmake)
endif()
