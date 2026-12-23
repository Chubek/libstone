cmake_minimum_required(VERSION 3.16)
include(GNUInstallDirs)
find_package(PkgConfig REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
set(TB_ELF_DEFAULT OFF)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../vendored/elfutils/lib/eu-config.h")
    set(TB_ELF_DEFAULT ON)
else()
    message(STATUS "Termbox: elfutils snapshot lacks lib/; defaulting to installed libelf")
endif()
option(TERMBOX_VENDORED_ELFUTILS "Build libelf from a complete vendored/elfutils snapshot" ${TB_ELF_DEFAULT})
if(TERMBOX_VENDORED_ELFUTILS)
    if(NOT TB_ELF_DEFAULT)
        message(FATAL_ERROR "Vendored elfutils lacks lib/eu-config.h; use -DTERMBOX_VENDORED_ELFUTILS=OFF with installed elfutils")
    endif()
    include(ExternalProject)
    find_program(TB_AUTORECONF autoreconf REQUIRED)
    find_program(TB_MAKE make REQUIRED)
    find_package(ZLIB REQUIRED)
    pkg_check_modules(TB_ZSTD REQUIRED IMPORTED_TARGET libzstd)
    set(TB_ELF_BUILD "${CMAKE_CURRENT_BINARY_DIR}/elfutils-build")
    set(TB_ELF_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/elfutils-source")
    ExternalProject_Add(termbox_elfutils_build
        SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../vendored/elfutils"
        BINARY_DIR "${TB_ELF_BUILD}"
        DOWNLOAD_COMMAND ""
        UPDATE_COMMAND ""
        PATCH_COMMAND ${CMAKE_COMMAND} -DSOURCE=<SOURCE_DIR> -DDESTINATION=${TB_ELF_SOURCE}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/stage_elfutils.cmake"
            COMMAND ${TB_AUTORECONF} -i -f "${TB_ELF_SOURCE}"
        CONFIGURE_COMMAND "${TB_ELF_SOURCE}/configure" --disable-debuginfod
            --disable-libdebuginfod --disable-nls --disable-werror
            "CC=${CMAKE_C_COMPILER}" "CFLAGS=-O2 -fPIC"
        BUILD_COMMAND ${TB_MAKE} -C lib
            COMMAND ${TB_MAKE} -C libelf
        INSTALL_COMMAND ""
        BUILD_BYPRODUCTS "${TB_ELF_BUILD}/libelf/libelf.a")
    add_library(termbox_elf STATIC IMPORTED)
    set_target_properties(termbox_elf PROPERTIES IMPORTED_LOCATION "${TB_ELF_BUILD}/libelf/libelf.a"
        INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/../vendored/elfutils/libelf"
        INTERFACE_LINK_LIBRARIES "ZLIB::ZLIB;PkgConfig::TB_ZSTD")
    add_dependencies(termbox_elf termbox_elfutils_build)
else()
    pkg_check_modules(TB_ELF REQUIRED IMPORTED_TARGET libelf)
    add_library(termbox_elf ALIAS PkgConfig::TB_ELF)
endif()
pkg_check_modules(TB_LMDB REQUIRED IMPORTED_TARGET lmdb)
# The current vendored/nng snapshot contains documentation only.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../vendored/nng/CMakeLists.txt")
    set(NNG_TESTS OFF CACHE BOOL "" FORCE)
    set(NNG_TOOLS OFF CACHE BOOL "" FORCE)
    add_subdirectory(../vendored/nng nng)
else()
    message(STATUS "Termbox: using installed NNG (vendored snapshot has no CMakeLists.txt)")
    find_path(TB_NNG_INCLUDE nng/nng.h REQUIRED)
    find_library(TB_NNG_LIBRARY nng REQUIRED)
    add_library(termbox_nng UNKNOWN IMPORTED)
    set_target_properties(termbox_nng PROPERTIES IMPORTED_LOCATION "${TB_NNG_LIBRARY}" INTERFACE_INCLUDE_DIRECTORIES "${TB_NNG_INCLUDE}")
endif()
# Installed tools are discovered relative to the running executable so that a
# relocated or non-default prefix works without build-tree overrides. Both
# bin/termboxctl and libexec/termbox sit one level below the prefix.
set(TERMBOX_TERMSCRIPT "termscript" CACHE STRING "Termscript driver; a bare name is resolved on PATH")
set(TERMBOX_SHELL "libsh" CACHE STRING "Vendored libshell CLI; a bare name is resolved on PATH")
set(TERMBOX_FONT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../vendored/free-programming-fonts" CACHE PATH "Font directory")
option(TERMBOX_BUILD_FRONTENDS "Build vendored Termscript and libshell" ON)
if(TERMBOX_BUILD_FRONTENDS)
    # Function scope keeps third-party test/documentation defaults local.
    function(termbox_frontends)
        set(BUILD_TESTING OFF)
        set(LIBSH_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        set(LIBSH_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(LIBSHELL_GENERATE_DOCS OFF CACHE BOOL "" FORCE)
        if(NOT TARGET termscript-driver)
            add_subdirectory(../vendored/termlib termlib)
        endif()
        if(NOT TARGET libsh)
            add_subdirectory(../vendored/libshell libshell)
        endif()
    endfunction()
    termbox_frontends()
endif()
add_library(termbox_core STATIC compile.c linker.c ipc.c db.cpp)
target_include_directories(termbox_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" PRIVATE ../vendored/lmdbxx)
target_compile_definitions(termbox_core PRIVATE _GNU_SOURCE _FILE_OFFSET_BITS=64)
target_link_libraries(termbox_core PUBLIC OpenSSL::Crypto termbox_elf PkgConfig::TB_LMDB)
if(TARGET termbox_nng)
    target_link_libraries(termbox_core PUBLIC termbox_nng)
else()
    target_link_libraries(termbox_core PUBLIC nng)
endif()
add_executable(termbox runtime.cpp)
add_executable(termboxctl termboxctl.c)
add_executable(termbox-server server.c)
set_source_files_properties(termboxctl.c server.c PROPERTIES LANGUAGE CXX)
foreach(target termbox termboxctl termbox-server)
    target_link_libraries(${target} PRIVATE termbox_core dombuild_services Threads::Threads)
    target_compile_definitions(${target} PRIVATE
        TB_TERMSCRIPT="${TERMBOX_TERMSCRIPT}" TB_SHELL="${TERMBOX_SHELL}"
        TB_FONTS="${TERMBOX_FONT_DIR}"
        # Resolved against the running executable's directory at runtime, so a
        # relocated or non-default prefix needs no rebuild. Only termboxctl
        # compiles these; both are relative to bin/.
        TB_RUNTIME="../${CMAKE_INSTALL_LIBEXECDIR}/termbox"
        TB_SCRIPTS="../${CMAKE_INSTALL_DATADIR}/termbox")
endforeach()
if(TERMBOX_BUILD_FRONTENDS)
    add_dependencies(termbox termscript-driver libsh)
    add_dependencies(termboxctl termscript-driver libsh)
endif()
install(TARGETS termbox RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})
install(TARGETS termboxctl termbox-server RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES termbox.tsc window.tsc DESTINATION ${CMAKE_INSTALL_DATADIR}/termbox)
install(FILES ../TermboxServer.service DESTINATION ${CMAKE_INSTALL_DATADIR}/termbox)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(termbox_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(DOMBUILD_BUILD_TESTS AND TERMBOX_BUILD_FRONTENDS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(TB_TEST_NATIVE "")
    if(TERMSCRIPT_NATIVE)
        set(TB_TEST_NATIVE --native)
    endif()
    add_test(NAME termbox_integration COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration.py --build ${CMAKE_BINARY_DIR}
        --source ${CMAKE_CURRENT_SOURCE_DIR} ${TB_TEST_NATIVE})
    set_tests_properties(termbox_integration PROPERTIES TIMEOUT 180)
endif()
