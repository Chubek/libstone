cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(ObjChain VERSION 0.1.0 LANGUAGES C CXX)
    set(_oc_standalone ON)
endif()
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "ObjChain currently targets Linux ELF")
endif()
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
option(OBJCHAIN_WITH_XTL "Enable executable Xtl object specifications" "${_oc_standalone}")
option(OBJCHAIN_WITH_CCAMR "Build the CCAMR link-plan tool" OFF)
option(OBJCHAIN_BUILD_TESTS "Build and register ObjChain tests" "${_oc_standalone}")
set(OBJCHAIN_DWARF "AUTO" CACHE STRING "Enable DWARF source lookup: AUTO, ON, or OFF")
set_property(CACHE OBJCHAIN_DWARF PROPERTY STRINGS AUTO ON OFF)
set(OBJCHAIN_XTL_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../headstone/Xtl" CACHE PATH
    "Xtl source directory; clear it to use an installed Xtl package")

add_library(objchain_lib STATIC
    buffstream.c strings.c sections.c builder.c names.c relocation.c backpatch.c
    readobj.c inspect_elf.c writeobj.c dumpobj.c obj2sexp.c sexp2obj.c relpos.c memorymap.c
    shared.c runtime.c spectxl.c pathsolve.c posdep.c ldscript.c api.c dwarfemit.c dwarfsym.c stdspec.cpp)
add_library(Sandstone::ObjChain ALIAS objchain_lib)
find_package(ZLIB REQUIRED)
target_link_libraries(objchain_lib PUBLIC ZLIB::ZLIB ${CMAKE_DL_LIBS})
set_target_properties(objchain_lib PROPERTIES OUTPUT_NAME objchain EXPORT_NAME ObjChain C_STANDARD 11
    C_STANDARD_REQUIRED ON C_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)
target_include_directories(objchain_lib PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/objchain>)
target_compile_options(objchain_lib PRIVATE -Wall -Wextra -Wpedantic)
target_compile_features(objchain_lib PRIVATE cxx_std_17)
set(_oc_has_dwarf OFF)
if(OBJCHAIN_DWARF STREQUAL "AUTO" OR OBJCHAIN_DWARF STREQUAL "ON")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(OBJCHAIN_ELFUTILS QUIET IMPORTED_TARGET libdw>=0.171 libelf)
    endif()
    if(TARGET PkgConfig::OBJCHAIN_ELFUTILS)
        set(_oc_has_dwarf ON)
        target_compile_definitions(objchain_lib PRIVATE OBJCHAIN_WITH_DWARF)
        target_link_libraries(objchain_lib PRIVATE PkgConfig::OBJCHAIN_ELFUTILS)
    elseif(OBJCHAIN_DWARF STREQUAL "ON")
        message(FATAL_ERROR "DWARF source lookup requires elfutils (libdw >= 0.171 and libelf)")
    endif()
elseif(NOT OBJCHAIN_DWARF STREQUAL "OFF")
    message(FATAL_ERROR "OBJCHAIN_DWARF must be AUTO, ON, or OFF")
endif()
if(OBJCHAIN_WITH_XTL)
    function(objchain_add_xtl)
        set(BUILD_TESTING OFF)
        set(XTL_USE_FFI OFF)
        set(XTL_USE_JIT OFF)
        set(XTL_USE_TTYPACK OFF)
        set(XTL_USE_ISOCLINE OFF)
        set(XTL_USE_MEMTKX OFF)
        add_subdirectory("${OBJCHAIN_XTL_SOURCE}" "${CMAKE_CURRENT_BINARY_DIR}/xtl" EXCLUDE_FROM_ALL)
    endfunction()
    if(NOT TARGET Xtl::xtl)
        if(OBJCHAIN_XTL_SOURCE)
            objchain_add_xtl()
        else()
            find_package(Xtl CONFIG REQUIRED)
        endif()
    endif()
    set(_spec "${CMAKE_CURRENT_SOURCE_DIR}/stdspec/prelude.tcl")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_spec}")
    file(READ "${_spec}" _spec_hex HEX)
    string(REGEX REPLACE "(..)" "0x\\1," _spec_hex "${_spec_hex}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/objchain_stdspec.h"
        "static const unsigned char oc_stdspec[] = { ${_spec_hex} 0 };\n")
    target_include_directories(objchain_lib PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(objchain_lib PRIVATE OBJCHAIN_WITH_XTL OBJCHAIN_EMBED_STDSPEC)
    target_link_libraries(objchain_lib PRIVATE Xtl::xtl)
endif()

add_executable(objchain startup.c)
target_link_libraries(objchain PRIVATE objchain_lib)
install(TARGETS objchain RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(OBJCHAIN_WITH_CCAMR)
    add_executable(objchain-link-ccamr ldccamr.cpp)
    target_compile_options(objchain-link-ccamr PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_features(objchain-link-ccamr PRIVATE cxx_std_17)
    target_link_libraries(objchain-link-ccamr PRIVATE Sandstone::ObjChain ${CMAKE_DL_LIBS})
    if(TARGET Headstone::CCAMR)
        target_link_libraries(objchain-link-ccamr PRIVATE Headstone::CCAMR)
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../headstone/CCAMR/include/ccamr/vm.hpp")
        target_include_directories(objchain-link-ccamr SYSTEM PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/../../headstone/CCAMR/include")
    else()
        find_package(CCAMR CONFIG REQUIRED)
        target_link_libraries(objchain-link-ccamr PRIVATE Headstone::CCAMR)
    endif()
    install(TARGETS objchain-link-ccamr RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
find_package(Threads REQUIRED)
add_executable(objchain-objdump objdump.cpp)
target_compile_features(objchain-objdump PRIVATE cxx_std_20)
target_include_directories(objchain-objdump PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/ttypack/include")
target_link_libraries(objchain-objdump PRIVATE Threads::Threads)
install(TARGETS objchain-objdump RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# The wrapper names are intentionally distinct from the compiled tools.
set(_oc_wrapper_names objchain-dump objchain-to-sexp objchain-from-sexp
    objchain-spec objchain-link-rel objchain-link-static objchain-link-spec
    objchain-host-link objchain-view)
set(_oc_wrapper_copies)
foreach(_name IN LISTS _oc_wrapper_names)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/bin/${_name}"
        "${CMAKE_CURRENT_BINARY_DIR}/wrappers/${_name}" COPYONLY)
    file(CHMOD "${CMAKE_CURRENT_BINARY_DIR}/wrappers/${_name}"
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    list(APPEND _oc_wrapper_copies "${CMAKE_CURRENT_BINARY_DIR}/wrappers/${_name}")
    install(PROGRAMS "${CMAKE_CURRENT_SOURCE_DIR}/bin/${_name}" DESTINATION ${CMAKE_INSTALL_BINDIR})
endforeach()
add_custom_target(objchain_wrappers ALL
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${_oc_wrapper_copies} "$<TARGET_FILE_DIR:objchain>"
    DEPENDS objchain
    VERBATIM)
install(TARGETS objchain_lib EXPORT ObjChainTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES shared.h objchain_api.h inspect_elf.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/objchain)
install(DIRECTORY stdspec/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/objchain/stdspec
    FILES_MATCHING PATTERN "*.hpp")
set(_oc_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/ObjChain")
configure_package_config_file(cmake/ObjChainConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/ObjChainConfig.cmake"
    INSTALL_DESTINATION "${_oc_package_dir}")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/ObjChainConfigVersion.cmake"
    VERSION 0.1.0 COMPATIBILITY SameMajorVersion)
install(EXPORT ObjChainTargets NAMESPACE Sandstone:: DESTINATION "${_oc_package_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/ObjChainConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/ObjChainConfigVersion.cmake" DESTINATION "${_oc_package_dir}")
if(OBJCHAIN_WITH_XTL)
    install(FILES stdspec/prelude.tcl DESTINATION ${CMAKE_INSTALL_DATADIR}/objchain
        RENAME objchain.tcl)
endif()
if(OBJCHAIN_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
