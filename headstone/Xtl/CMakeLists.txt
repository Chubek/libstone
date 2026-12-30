cmake_minimum_required(VERSION 3.20)
project(Xtl VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CTest)
include(CMakePackageConfigHelpers)
option(XTL_TCL91_COMPAT_ONLY "Build the real upstream Tcl 9.1 ABI compatibility executable only" OFF)
option(XTL_BUILD_TCL91_COMPAT "Also build xtlsh-tcl91 against upstream Tcl 9.1" OFF)
if(XTL_TCL91_COMPAT_ONLY OR XTL_BUILD_TCL91_COMPAT)
    include(cmake/Tcl91Compat.cmake)
    if(XTL_TCL91_COMPAT_ONLY)
        return()
    endif()
endif()
enable_language(ASM)
find_package(Threads REQUIRED)

option(XTL_USE_MEMTKX "Use MemTKX for memory management and GC" ON)
option(XTL_USE_TTYPACK "Use TTyPack for the interactive POSIX shell and local IPC" ${UNIX})
option(XTL_USE_ISOCLINE "Use isocline for interactive editing when TTyPack is disabled" ON)
option(XTL_BUILD_IXTL "Build the POSIX Amalgam8 REPLGen console" OFF)
option(XTL_USE_JIT "Compile hot IL traces with Sandstone on Linux x86-64" ON)
option(XTL_USE_BASELINE_JIT "Enable native prepared-command procedure code on Linux x86-64" ON)
option(XTL_USE_DYNAMO "Use Dynamo identity rewrites in native IL traces" ON)
option(XTL_USE_FFI "Enable native shared-library loading and dyncall" ${UNIX})
option(XTL_USE_INTERNAL_UTF8PROC "Compile repository utf8proc into Xtl" ON)

if(MSVC)
    add_compile_options(/W3)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Wno-unused-parameter)
endif()
if(UNIX)
    add_compile_definitions(_GNU_SOURCE _DEFAULT_SOURCE _POSIX_C_SOURCE=200809L)
endif()

set(XTL_THIRD_PARTY "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party")
set(XTL_PCRE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../leadstone/LibGLR/third_party/PCRE2")
if(NOT TARGET pcre2-8-static)
    function(xtl_add_pcre2)
        cmake_policy(SET CMP0077 NEW)
        set(BUILD_STATIC_LIBS ON)
        set(BUILD_SHARED_LIBS OFF)
        set(PCRE2_BUILD_TESTS OFF)
        set(PCRE2_BUILD_PCRE2GREP OFF)
        set(PCRE2_BUILD_PCRE2_8 ON)
        set(PCRE2_BUILD_PCRE2_16 OFF)
        set(PCRE2_BUILD_PCRE2_32 OFF)
        set(PCRE2_SUPPORT_UNICODE ON)
        set(PCRE2_SUPPORT_LIBZ OFF)
        set(PCRE2_SUPPORT_LIBBZ2 OFF)
        set(PCRE2_SUPPORT_LIBREADLINE OFF)
        add_subdirectory("${XTL_PCRE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/xtl-pcre2" EXCLUDE_FROM_ALL)
    endfunction()
    xtl_add_pcre2()
endif()
set_target_properties(pcre2-8-static PROPERTIES POSITION_INDEPENDENT_CODE ON)
get_target_property(XTL_PCRE_BINARY_DIR pcre2-8-static BINARY_DIR)
get_target_property(XTL_PCRE_SOURCE_DIR pcre2-8-static SOURCE_DIR)
set(XTL_TOM_DIR "${XTL_THIRD_PARTY}/libtommath")
set(XTL_ZLIB_DIR "${XTL_THIRD_PARTY}/metatk/third_party/PDF-Writer/Zlib")
file(GLOB XTL_TOM_SOURCES CONFIGURE_DEPENDS "${XTL_TOM_DIR}/bn_*.c")
set_source_files_properties(${XTL_TOM_SOURCES} PROPERTIES
    COMPILE_DEFINITIONS TCL_WITH_EXTERNAL_TOMMATH)
set(XTL_ZLIB_SOURCES adler32 compress crc32 deflate gzclose gzlib gzread
    gzwrite infback inffast inflate inftrees trees uncompr zutil)
list(TRANSFORM XTL_ZLIB_SOURCES PREPEND "${XTL_ZLIB_DIR}/")
list(TRANSFORM XTL_ZLIB_SOURCES APPEND ".c")
if(XTL_USE_FFI)
    set(XTL_TERM_DEPS "${XTL_THIRD_PARTY}/termlib/third_party")
    set(XTL_DYNCALL_DIR "${XTL_TERM_DEPS}/dyncall/dyncall")
    add_library(xtl_dyncall OBJECT
        ${XTL_DYNCALL_DIR}/dyncall_call.S
        ${XTL_DYNCALL_DIR}/dyncall_vector.c
        ${XTL_DYNCALL_DIR}/dyncall_struct.c
        ${XTL_DYNCALL_DIR}/dyncall_api.c
        ${XTL_DYNCALL_DIR}/dyncall_callvm.c
        ${XTL_DYNCALL_DIR}/dyncall_callvm_base.c
        ${XTL_DYNCALL_DIR}/dyncall_callf.c
    )
    set_target_properties(xtl_dyncall PROPERTIES POSITION_INDEPENDENT_CODE ON)
    set_source_files_properties(${XTL_DYNCALL_DIR}/dyncall_call.S PROPERTIES LANGUAGE ASM)
endif()

set(XTL_TRIA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../cornerstone/Tria")
add_library(xtl STATIC
    $<TARGET_OBJECTS:pcre2-8-static>
    ${XTL_TOM_SOURCES}
    ${XTL_ZLIB_SOURCES}
    ${XTL_TRIA_DIR}/tria.c
    src/api/xtl.c
    src/api/il_api.c
    src/dialects/load.c
    src/dialects/registry.c
    src/dialects/serialize.c
    src/dialects/syntactic_ext.c
    src/dsl/compile.c
    src/dsl/path.c
    src/dsl/register.c
    src/dsl/script.c
    src/frontend/liblr_bridge.cpp
    src/frontend/parser.c
    src/runtime/value.c
    src/runtime/interp.c
    src/runtime/result.c
    src/runtime/command.c
    src/runtime/variable.c
    src/runtime/frame.c
    src/runtime/namespace.c
    src/runtime/alias.c
    src/runtime/coroutine.c
    src/protocol/abnf.cpp
    src/protocol/protocol.cpp
    src/runtime/eval.c
    src/runtime/builtins.c
    src/runtime/jit_support.c
    src/runtime/commands/control.c
    src/runtime/commands/binary.c
    src/runtime/commands/string.c
    src/runtime/commands/list.c
    src/runtime/commands/regexp.c
    src/runtime/commands/dict.c
    src/runtime/commands/event.c
    src/runtime/commands/format_scan.c
    src/runtime/commands/trace.c
    src/compiler/lower.c
    src/compiler/compile_expr.c
    src/il/binder.c
    src/il/callgraph.c
    src/il/canonicalize.c
    src/il/capturecheck.c
    src/il/desugar.c
    src/il/elaborate.c
    src/il/emitter.c
    src/il/escapecheck.c
    src/il/importgraph.c
    src/il/minimizer.c
    src/il/optimizer.c
    src/il/peephole.c
    src/il/print.c
    src/il/resolver.c
    src/il/typecheck.c
    src/il/typeinfer.c
    src/vm/execute.c
    src/vm/trace_jit.cpp
    src/vm/proc_jit.c
    src/interop/tcl_compat.c
    src/interop/tcl_async.c
    src/interop/tcl_format.c
    src/interop/tcl_event.c
    src/interop/tcl_hash.c
    src/interop/tcl_package.c
    src/interop/package_discovery.c
    src/interop/tcl_parse.c
    src/interop/tcl_util.c
    src/interop/tcl_zlib.c
)
add_library(Xtl::xtl ALIAS xtl)
if(XTL_USE_BASELINE_JIT)
    target_compile_definitions(xtl PRIVATE XTL_BASELINE_JIT=1)
endif()
option(XTL_USE_MILLSTONE_GRAPH "Expose the checked Millstone graph package" ON)
if(XTL_USE_MILLSTONE_GRAPH)
    target_sources(xtl PRIVATE src/interop/millstone_graph.c)
    target_compile_definitions(xtl PRIVATE XTL_HAS_MILLSTONE_GRAPH=1)
endif()
set_target_properties(xtl PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(xtl PRIVATE XTL_DEFAULT_LIBRARY="${CMAKE_INSTALL_FULL_DATADIR}/xtl/library")
if(WIN32)
    target_link_libraries(xtl PRIVATE ws2_32)
    target_sources(xtl PRIVATE
        src/platform/windows/init.c
        src/platform/windows/file.c
        src/platform/windows/socket.c
    )
else()
    target_sources(xtl PRIVATE
        src/platform/unix/init.c
        src/platform/unix/file.c
        src/platform/unix/socket.c
    )
endif()
if(XTL_USE_FFI)
    target_compile_definitions(xtl PRIVATE XTL_HAS_FFI=1)
    target_sources(xtl PRIVATE
        $<TARGET_OBJECTS:xtl_dyncall>
        src/interop/ffi.c src/interop/dynalo_loader.cpp)
    target_include_directories(xtl SYSTEM PRIVATE "${XTL_DYNCALL_DIR}"
        "${XTL_TERM_DEPS}/dynalo/include")
    set_source_files_properties(src/runtime/builtins.c PROPERTIES
        COMPILE_DEFINITIONS Xtl_RegisterBuiltins=Xtl_RegisterBuiltins_Base)
endif()
target_include_directories(xtl PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${XTL_TOM_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_include_directories(xtl PRIVATE src src/frontend src/il src/runtime src/vm)
target_include_directories(xtl SYSTEM PRIVATE "${XTL_TRIA_DIR}")
target_include_directories(xtl SYSTEM PRIVATE "${XTL_TOM_DIR}" "${XTL_ZLIB_DIR}"
    "${XTL_PCRE_BINARY_DIR}" "${XTL_PCRE_SOURCE_DIR}/src")
target_include_directories(xtl SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../firestone")
target_include_directories(xtl SYSTEM PRIVATE "${XTL_THIRD_PARTY}/metatk/DSLtk")
target_link_libraries(xtl PRIVATE ${CMAKE_DL_LIBS})
set(XTL_PC_PRIVATE_LIBS "")
if(UNIX)
    target_link_libraries(xtl PRIVATE m)
    string(APPEND XTL_PC_PRIVATE_LIBS " -lm")
endif()
foreach(library IN LISTS CMAKE_DL_LIBS)
    string(APPEND XTL_PC_PRIVATE_LIBS " -l${library}")
endforeach()
# A C-only consumer of the installed archive still needs the C++ runtime
# selected by the compiler that built Xtl.
foreach(library IN LISTS CMAKE_CXX_IMPLICIT_LINK_LIBRARIES)
    if(library MATCHES "^(stdc\\+\\+|c\\+\\+|c\\+\\+abi|unwind)$")
        target_link_libraries(xtl PRIVATE "${library}")
        string(APPEND XTL_PC_PRIVATE_LIBS " -l${library}")
    endif()
endforeach()
set(XTL_NATIVE_JIT OFF)
if(XTL_USE_JIT AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
   AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$"
   AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(XTL_NATIVE_JIT ON)
    set(XTL_SANDSTONE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../sandstone")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${XTL_SANDSTONE_DIR}/isa/x86.isa")
    file(READ "${XTL_SANDSTONE_DIR}/isa/x86.isa" XTL_TRACE_ISA_SOURCE)
    configure_file(src/vm/xtl_trace_isa.hpp.in xtl_trace_isa.hpp @ONLY)
    target_compile_definitions(xtl PRIVATE XTL_NATIVE_TRACE=1)
    target_include_directories(xtl PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_include_directories(xtl SYSTEM PRIVATE
        "${XTL_SANDSTONE_DIR}/sandslab" "${XTL_SANDSTONE_DIR}/isa"
        "${XTL_THIRD_PARTY}/metatk/DSLtk")
    if(XTL_USE_DYNAMO)
        target_compile_definitions(xtl PRIVATE XTL_TRACE_DYNAMO=1)
        target_include_directories(xtl SYSTEM PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/../../cornerstone/Dynamo/host/include")
    endif()
endif()
set(XTL_PC_UTF8PROC_REQUIREMENT "")
if(UNIX)
    if(XTL_USE_INTERNAL_UTF8PROC)
        set(XTL_UTF8PROC_DIR "${XTL_THIRD_PARTY}/utf8proc")
        if(NOT EXISTS "${XTL_UTF8PROC_DIR}/utf8proc.c" OR
           NOT EXISTS "${XTL_UTF8PROC_DIR}/utf8proc_data.c" OR
           NOT EXISTS "${XTL_UTF8PROC_DIR}/utf8proc.h")
            message(FATAL_ERROR "Repository utf8proc sources missing at ${XTL_UTF8PROC_DIR}; supply them or set XTL_USE_INTERNAL_UTF8PROC=OFF")
        endif()
        target_sources(xtl PRIVATE "${XTL_UTF8PROC_DIR}/utf8proc.c")
        target_include_directories(xtl SYSTEM PRIVATE "${XTL_UTF8PROC_DIR}")
        target_compile_definitions(xtl PRIVATE UTF8PROC_STATIC)
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(XTL_UTF8PROC REQUIRED IMPORTED_TARGET libutf8proc>=2.12)
        target_link_libraries(xtl PRIVATE PkgConfig::XTL_UTF8PROC)
        set(XTL_PC_UTF8PROC_REQUIREMENT "libutf8proc >= 2.12")
    endif()
    target_sources(xtl PRIVATE src/interop/tcl_thread.c src/interop/tcl_environment.c
        src/interop/tcl_channels.c src/runtime/commands/filesystem.c
        src/runtime/commands/channels.c src/interop/tcl_unicode.c
        src/interop/tcl_encoding.c src/ir/channel.c src/ir/transform.c)
endif()
if(UNIX OR XTL_USE_MEMTKX OR XTL_NATIVE_JIT)
    target_link_libraries(xtl PRIVATE Threads::Threads)
    string(APPEND XTL_PC_PRIVATE_LIBS " ${CMAKE_THREAD_LIBS_INIT}")
endif()
set_target_properties(xtl PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
if(XTL_USE_MEMTKX)
    target_sources(xtl PRIVATE src/runtime/xtlmt_heap.cpp)
    target_compile_definitions(xtl PRIVATE XTL_HAS_MEMTKX)
    target_include_directories(xtl SYSTEM PRIVATE "${XTL_THIRD_PARTY}/memtkx/include")
endif()

add_executable(xtlsh tools/xtlsh.c tools/xtlsh_startup.c)
target_link_libraries(xtlsh PRIVATE xtl)
if(XTL_USE_FFI)
    set_target_properties(xtlsh PROPERTIES ENABLE_EXPORTS ON)
endif()
if(XTL_USE_TTYPACK)
    if(NOT UNIX)
        message(FATAL_ERROR "The TTyPack shell requires a POSIX platform")
    endif()
    if(NOT TARGET TTyPack::TTyUtils)
        set(TTYPACK_BUILD_TESTS OFF)
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../leadstone/TTyPack" ttypack EXCLUDE_FROM_ALL)
    endif()
    target_sources(xtlsh PRIVATE tools/xtlsh_tty.cpp)
    target_compile_definitions(xtlsh PRIVATE XTL_HAS_TTYPACK=1)
    target_link_libraries(xtlsh PRIVATE TTyPack::TTyUtils)
elseif(XTL_USE_ISOCLINE)
    if(NOT TARGET isocline)
        set(IC_BUILD_TESTS OFF)
        set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
        add_subdirectory("${XTL_THIRD_PARTY}/isocline" isocline EXCLUDE_FROM_ALL)
        unset(CMAKE_POLICY_DEFAULT_CMP0077)
    endif()
    target_compile_definitions(xtlsh PRIVATE XTL_HAS_ISOCLINE=1)
    target_link_libraries(xtlsh PRIVATE isocline)
endif()

if(XTL_BUILD_IXTL)
    add_subdirectory(repl)
endif()

add_executable(ildump tools/ildump.c)
target_link_libraries(ildump PRIVATE xtl)
target_include_directories(ildump PRIVATE src)

add_executable(tcl2c tools/tcl2c.c)
add_executable(xtl-aot tools/xtl-aot.c)
target_include_directories(xtl-aot PRIVATE src src/il)
target_link_libraries(xtl-aot PRIVATE xtl)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

configure_package_config_file(cmake/XtlConfig.cmake.in XtlConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Xtl)
if(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
    set(XTL_PC_PREFIX "${CMAKE_INSTALL_PREFIX}")
    set(XTL_PC_LIBDIR "${CMAKE_INSTALL_LIBDIR}")
else()
    file(RELATIVE_PATH _xtl_pc_root "/prefix/${CMAKE_INSTALL_LIBDIR}/pkgconfig" "/prefix")
    set(XTL_PC_PREFIX "\${pcfiledir}/${_xtl_pc_root}")
    set(XTL_PC_LIBDIR "\${prefix}/${CMAKE_INSTALL_LIBDIR}")
endif()
if(IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}")
    set(XTL_PC_INCLUDEDIR "${CMAKE_INSTALL_INCLUDEDIR}")
else()
    set(XTL_PC_INCLUDEDIR "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
endif()
configure_file(cmake/Xtl.pc.in xtl.pc @ONLY)

install(TARGETS xtl xtlsh ildump tcl2c xtl-aot EXPORT XtlTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(FILES include/xtl.h include/tcl.h include/tclTomMath.h include/xtl_tcl_util.h
    include/xtl_tcl_async.h include/xtl_tcl_unicode.h include/xtl_tcl_encoding.h
    include/xtl_tcl_thread.h
    include/xtl_tcl_environment.h include/xtl_tcl_channels.h include/xtl_tcl_zlib.h
    include/xtl_tcl_parse.h include/xtl_dialect.h include/xtl_dsl.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES "${XTL_TOM_DIR}/tommath.h" DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/xtl.pc DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
install(EXPORT XtlTargets FILE XtlTargets.cmake NAMESPACE Xtl:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Xtl)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/XtlConfig.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Xtl)

install(DIRECTORY library/ DESTINATION ${CMAKE_INSTALL_DATADIR}/xtl/library)
install(PROGRAMS tools/xtlproject tools/xtlbuild tools/xtlrepo tools/xtl-kbind DESTINATION ${CMAKE_INSTALL_BINDIR})
