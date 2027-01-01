cmake_minimum_required(VERSION 3.16)
project(Jiterati VERSION 0.1.0 LANGUAGES CXX C)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(JITERATI_BUILD_TESTS "Build Jiterati tests" OFF)
option(JITERATI_BUILD_EXAMPLES "Build Jiterati examples" OFF)
option(JITERATI_BUILD_LUA "Build Lua/Sol2 bindings" ON)
option(JITERATI_BUILD_DOCS "Enable the documentation target" ON)

# ---------------------------------------------------------------------------
# pkg-config: configure jiterati.pc
# ---------------------------------------------------------------------------
set(JITERATI_PC_FILE ${CMAKE_CURRENT_BINARY_DIR}/jiterati.pc)
file(RELATIVE_PATH JITERATI_PC_PREFIX "${CMAKE_INSTALL_FULL_LIBDIR}/pkgconfig"
    "${CMAKE_INSTALL_PREFIX}")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/jiterati.pc.in"
    "${JITERATI_PC_FILE}"
    @ONLY
)

# ---------------------------------------------------------------------------
# Public headers
# ---------------------------------------------------------------------------
set(JITERATI_PUBLIC_HEADERS
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-BE.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-MachineIR.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-Macro.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-Pass.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-Plugin.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-JIT.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-SIMD.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-DSL.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-DocIR.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-Asm.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-Bytecode.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-Disasm.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-Native.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-Trace.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/Jiterati-VM.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/include/DSLtk.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/BE/ISA/IsaBackend.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/DocIR/Kernels.hpp
)

# Backend sources
set(JITERATI_BACKEND_SOURCES
    src/JIT.cpp
    BE/Pipeline.cpp
    BE/RiscScalar.cpp
    BE/Metadata.cpp
    BE/AMD64/AMD64.cpp
    BE/AMD64/Backend.cpp
    BE/AMD64/ISel.cpp
    BE/AMD64/RegAlloc.cpp
    BE/AMD64/Rewrite.cpp
    BE/AMD64/Peephole.cpp
    BE/AMD64/Emit.cpp
    BE/AMD64/IRCompiler.cpp
    BE/AArch64/AArch64.cpp
    BE/AArch64/ISel.cpp
    BE/AArch64/RegAlloc.cpp
    BE/AArch64/Rewrite.cpp
    BE/AArch64/Peephole.cpp
    BE/AArch64/Emit.cpp
    BE/AArch64/IRCompiler.cpp
    BE/RV64/RV64.cpp
    BE/RV64/ISel.cpp
    BE/RV64/RegAlloc.cpp
    BE/RV64/Rewrite.cpp
    BE/RV64/Peephole.cpp
    BE/RV64/Emit.cpp
    BE/RV64/IRCompiler.cpp
    BE/WASM/WASM.cpp
    BE/WASM/ISel.cpp
    BE/WASM/RegAlloc.cpp
    BE/WASM/Peephole.cpp
    BE/WASM/Emit.cpp
    BE/WASM/IRCompiler.cpp
    BE/ISA/IsaBackend.cpp
    DocIR/Kernels.cpp
    src/JITBackends.cpp
    src/Bytecode.cpp
    src/Native.cpp
    src/MetaTrace.cpp
    src/TraceMachines.cpp
    IR/AST.cpp
    IR/TAC.cpp
    IR/Terse.cpp
    IR/Analyze.cpp
    IR/MachineIR.cpp
    IR/Rewrite.cpp
    IR/Peephole.cpp
    IR/Parse.cpp
)

# Pass library sources
include(Passlib/CMakeLists.txt)

# Plugin sources
set(JITERATI_PLUGIN_SOURCES
    Plugins/BURSISel.cpp
    Plugins/MaxMunchISel.cpp
    Plugins/ListISched.cpp
)

# DSL / JBL / JPL
set(JITERATI_DSL_SOURCES
    src/Jiterati-JBL.cpp
    src/Jiterati-JPL.cpp
)

if(JITERATI_BUILD_DOCS)
    add_subdirectory(docs)

    # Build docs during installation
    install(CODE "
        message(STATUS \"Building Jiterati documentation...\")
        execute_process(
            COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target docs
        )
    ")

    # Install generated HTML documentation
    install(
        DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/docs/html"
        DESTINATION ${CMAKE_INSTALL_DOCDIR}
        OPTIONAL
    )
endif()


# ---------------------------------------------------------------------------
# Core library: backends + passes + plugins + DSLs
# ---------------------------------------------------------------------------
add_library(jiterati STATIC
    ${JITERATI_BACKEND_SOURCES}
    ${JITERATI_PASS_SOURCES}
    ${JITERATI_PLUGIN_SOURCES}
    ${JITERATI_DSL_SOURCES}
)

target_include_directories(jiterati PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sol2/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/xsimd/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/simdette/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/metatk
)

if(JITERATI_BUILD_LUA)
    find_package(Lua 5.4 EXACT QUIET)
    if(LUA_FOUND)
        add_library(jiterati_lua_objects OBJECT Lua/JiteratiBinding.cpp Lua/VMSynthesis.cpp)
        target_compile_definitions(jiterati_lua_objects PRIVATE JITERATI_LUA_MODULE)
        target_include_directories(jiterati_lua_objects SYSTEM PRIVATE ${LUA_INCLUDE_DIR})
        target_link_libraries(jiterati_lua_objects PRIVATE jiterati)
        set_target_properties(jiterati jiterati_lua_objects PROPERTIES POSITION_INDEPENDENT_CODE ON)

        add_library(jiterati_lua STATIC $<TARGET_OBJECTS:jiterati_lua_objects>)
        target_include_directories(jiterati_lua SYSTEM PUBLIC ${LUA_INCLUDE_DIR})
        target_link_libraries(jiterati_lua PUBLIC jiterati ${LUA_LIBRARIES})

        add_library(ljiterati MODULE $<TARGET_OBJECTS:jiterati_lua_objects>)
        target_link_libraries(ljiterati PRIVATE jiterati ${LUA_LIBRARIES})
        set_target_properties(ljiterati PROPERTIES PREFIX "")

        install(TARGETS jiterati_lua ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
        install(TARGETS ljiterati LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/lua/5.4
                                 RUNTIME DESTINATION ${CMAKE_INSTALL_LIBDIR}/lua/5.4)
        install(DIRECTORY Macros/ DESTINATION ${CMAKE_INSTALL_DATADIR}/jiterati/macros
                FILES_MATCHING PATTERN "*.lua")

        configure_file(cmake/jiterati-lua.pc.in jiterati-lua.pc @ONLY)
        install(FILES "${CMAKE_CURRENT_BINARY_DIR}/jiterati-lua.pc"
                DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
    else()
        message(STATUS "Lua 5.4 development files not found; Lua SDK disabled")
    endif()
endif()

# Optional native assemblers/disassemblers. These stay OFF by default because
# third_party/keystone and third_party/capstone require building their
# (large) libraries; enabling them also defines the matching
# JITERATI_USE_* macro consumed by Jiterati-Asm.hpp / Jiterati-Disasm.hpp.
option(JITERATI_USE_KEYSTONE "Assemble via third_party/keystone" OFF)
option(JITERATI_USE_CAPSTONE "Disassemble via third_party/capstone" OFF)
option(JITERATI_USE_TERMLIB "Colored views via libstone termlib" OFF)

if(JITERATI_USE_KEYSTONE)
    target_include_directories(jiterati PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/keystone/include)
    target_compile_definitions(jiterati PUBLIC JITERATI_USE_KEYSTONE=1)
endif()
if(JITERATI_USE_CAPSTONE)
    target_include_directories(jiterati PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/capstone/include)
    target_compile_definitions(jiterati PUBLIC JITERATI_USE_CAPSTONE=1)
endif()
if(JITERATI_USE_TERMLIB)
    target_include_directories(jiterati PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/termlib)
    target_compile_definitions(jiterati PUBLIC JITERATI_USE_TERMLIB=1)
endif()

# ---------------------------------------------------------------------------
# Install vendored third_party components
# ---------------------------------------------------------------------------

# Base install location for third-party dependencies
set(JITERATI_TP_INSTALL_DIR ${CMAKE_INSTALL_INCLUDEDIR}/jiterati/third_party)

# CLI11 (header-only)
install(
    DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/third_party/CLI11/
    DESTINATION ${JITERATI_TP_INSTALL_DIR}/CLI11
    FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h"
)

# sol2 (header-only)
install(
    DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sol2/include/
    DESTINATION ${JITERATI_TP_INSTALL_DIR}/sol2/include
    FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h"
)

# Lua (vendored headers — if you ship your own Lua)
# If you rely on system Lua, remove this section.
install(
    DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua/
    DESTINATION ${JITERATI_TP_INSTALL_DIR}/lua
    FILES_MATCHING PATTERN "*.h"
)

# zstd (headers)
install(
    DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/third_party/zstd/
    DESTINATION ${JITERATI_TP_INSTALL_DIR}/zstd
    FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp"
)

# zstd library (static)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/zstd/libzstd.a)
    install(
        FILES ${CMAKE_CURRENT_SOURCE_DIR}/third_party/zstd/libzstd.a
        DESTINATION lib
    )
endif()


# ---------------------------------------------------------------------------
# Examples
# ---------------------------------------------------------------------------
if(JITERATI_BUILD_EXAMPLES)
    add_executable(jiterati_square examples/square.cpp)
    target_link_libraries(jiterati_square PRIVATE jiterati)

    add_executable(jiterati_abs examples/abs.cpp)
    target_link_libraries(jiterati_abs PRIVATE jiterati)

    file(GLOB JITERATI_API_EXAMPLES CONFIGURE_DEPENDS examples/API/*.cpp)
    foreach(example_source IN LISTS JITERATI_API_EXAMPLES)
        get_filename_component(example_name ${example_source} NAME_WE)
        set(example_target jiterati_api_${example_name})
        add_executable(${example_target} ${example_source})
        target_link_libraries(${example_target} PRIVATE jiterati)
    endforeach()
endif()

add_executable(Jiterati-CLI src/Jiterati-CLI.cpp)
target_link_libraries(Jiterati-CLI PRIVATE jiterati)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(JITERATI_BUILD_TESTS)
    enable_testing()

    add_executable(jiterati_test_core tests/test_core.cpp)
    target_link_libraries(jiterati_test_core PRIVATE jiterati)
    add_test(NAME core COMMAND jiterati_test_core)

    add_executable(jiterati_test_passes tests/test_passes.cpp)
    target_link_libraries(jiterati_test_passes PRIVATE jiterati)
    add_test(NAME passes COMMAND jiterati_test_passes)

    add_executable(jiterati_test_pass_loops tests/test_pass_loops.cpp)
    target_link_libraries(jiterati_test_pass_loops PRIVATE jiterati)
    add_test(NAME pass_loops COMMAND jiterati_test_pass_loops)

    add_executable(jiterati_test_jbl tests/test_jbl.cpp)
    target_link_libraries(jiterati_test_jbl PRIVATE jiterati)
    add_test(NAME jbl COMMAND jiterati_test_jbl)

    add_executable(jiterati_test_plugins tests/test_plugins.cpp)
    target_link_libraries(jiterati_test_plugins PRIVATE jiterati)
    add_test(NAME plugins COMMAND jiterati_test_plugins)

    add_executable(jiterati_test_backend_metadata tests/test_backend_metadata.cpp)
    target_link_libraries(jiterati_test_backend_metadata PRIVATE jiterati)
    add_test(NAME backend_metadata COMMAND jiterati_test_backend_metadata)

    add_executable(jiterati_test_new_features tests/test_new_features.cpp)
    target_link_libraries(jiterati_test_new_features PRIVATE jiterati)
    add_test(NAME new_features COMMAND jiterati_test_new_features)

    add_executable(jiterati_test_native tests/test_native.cpp)
    target_link_libraries(jiterati_test_native PRIVATE jiterati)
    add_test(NAME native COMMAND jiterati_test_native)

    add_executable(jiterati_test_trace tests/test_trace.cpp)
    target_link_libraries(jiterati_test_trace PRIVATE jiterati)
    add_test(NAME trace COMMAND jiterati_test_trace)

    if(TARGET jiterati_lua)
        add_executable(jiterati_test_lua tests/test_lua.cpp)
        target_link_libraries(jiterati_test_lua PRIVATE jiterati_lua)
        add_test(NAME lua COMMAND jiterati_test_lua)
        set_tests_properties(lua PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

        add_executable(jiterati_test_vm_synthesis tests/test_vm_synthesis.cpp)
        target_link_libraries(jiterati_test_vm_synthesis PRIVATE jiterati_lua)
        add_test(NAME vm_synthesis COMMAND jiterati_test_vm_synthesis
            "${CMAKE_CURRENT_SOURCE_DIR}/examples/vm_synthesis.lua")

        find_program(JITERATI_LUA_EXECUTABLE NAMES lua5.4 lua54)
        if(JITERATI_LUA_EXECUTABLE)
            add_test(NAME lua_module COMMAND "${JITERATI_LUA_EXECUTABLE}" -e
                "local j = require('ljiterati'); assert(j.macro and j.graph and j.vm)")
            set_tests_properties(lua_module PROPERTIES
                ENVIRONMENT "LUA_CPATH=$<TARGET_FILE_DIR:ljiterati>/?${CMAKE_SHARED_MODULE_SUFFIX}")
        endif()
    endif()

    add_test(NAME cli_help COMMAND Jiterati-CLI help)
    add_test(NAME cli_pass_list COMMAND Jiterati-CLI pass --list)
    set_tests_properties(cli_pass_list PROPERTIES PASS_REGULAR_EXPRESSION "UnsignedDivisionReduction")
    add_test(NAME cli_parse COMMAND Jiterati-CLI parse ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/valid.terse)
    add_test(NAME cli_validate COMMAND Jiterati-CLI validate ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/valid.terse)
    add_test(NAME cli_format COMMAND Jiterati-CLI format ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/valid.terse)
    add_test(NAME cli_compile COMMAND Jiterati-CLI compile --target amd64 --emit asm ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/valid.terse)
    add_test(NAME cli_package_pack COMMAND Jiterati-CLI package --pack ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/package/package.sh --out ${CMAKE_CURRENT_BINARY_DIR}/cli-fixture.jpkg)
    add_test(NAME cli_package_validate COMMAND Jiterati-CLI package --validate ${CMAKE_CURRENT_BINARY_DIR}/cli-fixture.jpkg)
    add_test(NAME cli_package_manifest COMMAND Jiterati-CLI package --view-manifest ${CMAKE_CURRENT_BINARY_DIR}/cli-fixture.jpkg)
    add_test(NAME cli_package_list_plugins COMMAND Jiterati-CLI package --list-plugins ${CMAKE_CURRENT_BINARY_DIR}/cli-fixture.jpkg)
    add_test(NAME cli_package_malformed COMMAND Jiterati-CLI package --validate ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/malformed/missing-name.jpkg)
    add_test(NAME cli_package_pack_rejects_undeclared_file COMMAND Jiterati-CLI package --pack ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/package-extra/package.sh --out ${CMAKE_CURRENT_BINARY_DIR}/bad-extra.jpkg)
    add_test(NAME cli_package_install COMMAND ${CMAKE_COMMAND} -E env JITERATI_HOME=${CMAKE_CURRENT_BINARY_DIR}/jiterati-home $<TARGET_FILE:Jiterati-CLI> package --install ${CMAKE_CURRENT_BINARY_DIR}/cli-fixture.jpkg)
    add_test(NAME cli_package_verify COMMAND ${CMAKE_COMMAND} -E env JITERATI_HOME=${CMAKE_CURRENT_BINARY_DIR}/jiterati-home $<TARGET_FILE:Jiterati-CLI> package --verify cli-fixture)
    add_test(NAME cli_package_remove COMMAND ${CMAKE_COMMAND} -E env JITERATI_HOME=${CMAKE_CURRENT_BINARY_DIR}/jiterati-home $<TARGET_FILE:Jiterati-CLI> package --remove cli-fixture)
    set_tests_properties(cli_package_validate cli_package_manifest cli_package_list_plugins PROPERTIES DEPENDS cli_package_pack)
    set_tests_properties(cli_package_malformed cli_package_pack_rejects_undeclared_file PROPERTIES WILL_FAIL TRUE)
    set_tests_properties(cli_package_install PROPERTIES DEPENDS cli_package_pack)
    set_tests_properties(cli_package_verify PROPERTIES DEPENDS cli_package_install)
    set_tests_properties(cli_package_remove PROPERTIES DEPENDS cli_package_verify)

    file(GLOB JITERATI_IR_EXAMPLES CONFIGURE_DEPENDS examples/IR/*.ir)
    foreach(example_ir IN LISTS JITERATI_IR_EXAMPLES)
        get_filename_component(example_name ${example_ir} NAME_WE)
        add_test(NAME ir_example_${example_name} COMMAND Jiterati-CLI validate ${example_ir})
    endforeach()
endif()

# ---------------------------------------------------------------------------
# Install rules
# ---------------------------------------------------------------------------
install(FILES ${JITERATI_PUBLIC_HEADERS} DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/jiterati)
install(FILES IR/IR.hpp IR/ICompiler.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/jiterati/IR)
install(TARGETS jiterati ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(TARGETS Jiterati-CLI RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Install pkg-config file
install(
    FILES "${JITERATI_PC_FILE}"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)
