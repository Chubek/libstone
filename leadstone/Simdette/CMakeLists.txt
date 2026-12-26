# ============================================================================
# Simdette CMake Configuration
# ============================================================================

cmake_minimum_required(VERSION 3.14)
project(Simdette
    VERSION 0.2.1
    DESCRIPTION "Header-only C++20 SIMD abstraction library"
    LANGUAGES CXX
)
include(GNUInstallDirs)

# ============================================================================
# Options
# ============================================================================

option(SIMDETTE_BUILD_TESTS "Build test suite" OFF)
option(SIMDETTE_BUILD_EXAMPLES "Build example programs" OFF)
option(SIMDETTE_BUILD_BENCHMARKS "Build benchmark programs" OFF)
option(SIMDETTE_BUILD_DOCS "Build documentation" ON)
option(SIMDETTE_INSTALL "Install library and documentation" ON)
option(SIMDETTE_INSTALL_DOCS "Install generated documentation" ON)

# ============================================================================
# Project Configuration
# ============================================================================

# Use C++20
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ============================================================================
# Library Target
# ============================================================================

# Add interface library (header-only)
add_library(simdette INTERFACE)
add_library(Simdette::simdette ALIAS simdette)

# Include directories
target_include_directories(simdette INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# Compile features
target_compile_features(simdette INTERFACE cxx_std_20)

# ISA selection belongs to the consuming translation unit. Never export
# -mavx512f (or any host-specific instruction flags) to every consumer.
option(SIMDETTE_FORCE_SCALAR "Use scalar default and disable native dispatch" OFF)
option(SIMDETTE_FORCE_PORTABLE "Disable compiler vector types and native dispatch" OFF)
if(SIMDETTE_FORCE_SCALAR)
    target_compile_definitions(simdette INTERFACE SIMDETTE_FORCE_SCALAR=1)
elseif(SIMDETTE_FORCE_PORTABLE)
    target_compile_definitions(simdette INTERFACE SIMDETTE_FORCE_PORTABLE=1)
endif()

# ============================================================================
# Tests (optional)
# ============================================================================

if(SIMDETTE_BUILD_TESTS)
    enable_testing()

    add_subdirectory(tests)

endif()

# ============================================================================
# Examples (optional)
# ============================================================================

if(SIMDETTE_BUILD_EXAMPLES)
    file(GLOB EXAMPLE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/examples/*.cpp")

    foreach(EXAMPLE_SRC ${EXAMPLE_SOURCES})
        get_filename_component(EXAMPLE_NAME ${EXAMPLE_SRC} NAME_WE)

        add_executable(${EXAMPLE_NAME} ${EXAMPLE_SRC})
        target_link_libraries(${EXAMPLE_NAME} PRIVATE simdette)

        # Copy to build directory for easy access
        set_target_properties(${EXAMPLE_NAME} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/examples
        )
    endforeach()
endif()

# ============================================================================
# Benchmarks (optional)
# ============================================================================

if(SIMDETTE_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

# ============================================================================
# Documentation
# ============================================================================

if(SIMDETTE_BUILD_DOCS)
    find_program(DOXYGEN_EXECUTABLE doxygen)

    set(SIMDETTE_DOXYGEN_INPUT_DIR
        "${CMAKE_CURRENT_SOURCE_DIR}"
    )

    set(SIMDETTE_DOXYGEN_MANUAL_DIR
        "${CMAKE_CURRENT_SOURCE_DIR}/docs/manual"
    )

    set(SIMDETTE_DOXYGEN_WORK_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/docs"
    )

    set(SIMDETTE_DOXYGEN_OUTPUT_DIR
        "${SIMDETTE_DOXYGEN_WORK_DIR}/doxygen"
    )

    if(DOXYGEN_EXECUTABLE)
        file(MAKE_DIRECTORY "${SIMDETTE_DOXYGEN_WORK_DIR}")

        configure_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/docs/Doxyfile.in"
            "${SIMDETTE_DOXYGEN_WORK_DIR}/Doxyfile"
            @ONLY
        )

        add_custom_command(
            OUTPUT
                "${SIMDETTE_DOXYGEN_OUTPUT_DIR}/html/index.html"
            COMMAND
                ${DOXYGEN_EXECUTABLE}
                "${SIMDETTE_DOXYGEN_WORK_DIR}/Doxyfile"
            WORKING_DIRECTORY
                "${SIMDETTE_DOXYGEN_WORK_DIR}"
            DEPENDS
                "${SIMDETTE_DOXYGEN_WORK_DIR}/Doxyfile"
                "${CMAKE_CURRENT_SOURCE_DIR}/docs/manual/index.md"
            COMMENT
                "Generating Doxygen documentation"
            VERBATIM
        )

        add_custom_target(doc
            DEPENDS
                "${SIMDETTE_DOXYGEN_OUTPUT_DIR}/html/index.html"
        )

        add_custom_target(docs
            DEPENDS doc
        )
    else()
        message(WARNING "Doxygen not found: documentation targets will be unavailable")
    endif()
endif()

# ============================================================================
# Installation
# ============================================================================

if(SIMDETTE_INSTALL)
    include(CMakePackageConfigHelpers)

    # Install headers
    install(DIRECTORY include/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        COMPONENT simdette_dev
    )

    # Install CMake config
    install(TARGETS simdette
        EXPORT SimdetteTargets
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )

    install(EXPORT SimdetteTargets
        FILE SimdetteTargets.cmake
        NAMESPACE Simdette::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Simdette
        COMPONENT simdette_dev
    )

    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/SimdetteConfigVersion.cmake"
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion
    )

    configure_package_config_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/SimdetteConfig.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/SimdetteConfig.cmake"
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Simdette
    )

    install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/SimdetteConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/SimdetteConfigVersion.cmake"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Simdette
        COMPONENT simdette_dev
    )

    # Install documentation
    if(SIMDETTE_BUILD_DOCS)
        install(DIRECTORY docs/manual/
            DESTINATION ${CMAKE_INSTALL_DOCDIR}
            COMPONENT docs
        )

        if(
            SIMDETTE_INSTALL_DOCS
            AND DOXYGEN_EXECUTABLE
            AND EXISTS "${SIMDETTE_DOXYGEN_OUTPUT_DIR}/html"
        )
            install(
                DIRECTORY
                    "${SIMDETTE_DOXYGEN_OUTPUT_DIR}/html/"
                DESTINATION
                    ${CMAKE_INSTALL_DOCDIR}/api
                COMPONENT
                    docs
            )
        endif()
    endif()
endif()

# ============================================================================
# Summary
# ============================================================================

message(STATUS "")
message(STATUS "Simdette ${PROJECT_VERSION} Configuration Summary")
message(STATUS "================================================")
message(STATUS "  Build type:        ${CMAKE_BUILD_TYPE}")
message(STATUS "  C++ Standard:      ${CMAKE_CXX_STANDARD}")
message(STATUS "  Build tests:       ${SIMDETTE_BUILD_TESTS}")
message(STATUS "  Build examples:    ${SIMDETTE_BUILD_EXAMPLES}")
message(STATUS "  Build benchmarks:  ${SIMDETTE_BUILD_BENCHMARKS}")
message(STATUS "  Build docs:        ${SIMDETTE_BUILD_DOCS}")
message(STATUS "  Install:           ${SIMDETTE_INSTALL}")
message(STATUS "  Compiler:          ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "================================================")
message(STATUS "")
