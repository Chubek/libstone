cmake_minimum_required(VERSION 3.20)

project(
    TTyPack
    VERSION 0.1.0
    DESCRIPTION "Header-only C++20 terminal libraries"
    LANGUAGES CXX
)

include(CTest)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(THREADS_PREFER_PTHREAD_FLAG TRUE)
find_package(Threads REQUIRED)

option(
    TTYPACK_BUILD_TESTS
    "Build the standalone TTyPack test programs"
    "${BUILD_TESTING}"
)
option(
    TTYPACK_BUILD_DOCS
    "Add the Doxygen documentation target"
    OFF
)

add_library(TTyTk INTERFACE)
add_library(TTyPack::TTyTk ALIAS TTyTk)

target_compile_features(TTyTk INTERFACE cxx_std_20)
target_link_libraries(TTyTk INTERFACE Threads::Threads)
target_include_directories(
    TTyTk
    INTERFACE
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

add_library(TTyUtils INTERFACE)
add_library(TTyPack::TTyUtils ALIAS TTyUtils)

target_compile_features(TTyUtils INTERFACE cxx_std_20)
target_link_libraries(TTyUtils INTERFACE TTyTk)
target_include_directories(
    TTyUtils
    INTERFACE
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

option(TTYPACK_WITH_TLS "Enable OpenSSL TLS and authenticated terminal sharing" OFF)
option(TTYPACK_WITH_SSH "Enable libssh2 SSH2 client support" OFF)

if(TTYPACK_WITH_TLS)
    find_package(OpenSSL 1.1.1 REQUIRED)
    target_compile_definitions(TTyUtils INTERFACE TTYPACK_WITH_TLS)
    target_link_libraries(TTyUtils INTERFACE OpenSSL::SSL OpenSSL::Crypto)
endif()

if(TTYPACK_WITH_SSH)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBSSH2 REQUIRED IMPORTED_TARGET libssh2>=1.11.1)
    target_compile_definitions(TTyUtils INTERFACE TTYPACK_WITH_SSH)
    target_link_libraries(TTyUtils INTERFACE PkgConfig::LIBSSH2)
endif()

if(TTYPACK_BUILD_TESTS)
    enable_testing()

    file(
        GLOB TEST_SOURCES
        CONFIGURE_DEPENDS
        "${PROJECT_SOURCE_DIR}/tests/*.test.cpp"
    )

    foreach(test_source IN LISTS TEST_SOURCES)
        get_filename_component(test_file "${test_source}" NAME)
        string(
            REGEX REPLACE
            "\\.test\\.cpp$"
            ""
            test_name
            "${test_file}"
        )
        string(REGEX REPLACE "[^A-Za-z0-9_]" "_" test_target "${test_name}")

        add_executable("${test_target}" "${test_source}")
        target_compile_features("${test_target}" PRIVATE cxx_std_20)
        target_compile_options(
            "${test_target}"
            PRIVATE
                -Wall
                -Wextra
                -Wpedantic
                -UNDEBUG
        )

        if(test_name MATCHES "^TTyUtils-")
            target_link_libraries("${test_target}" PRIVATE TTyUtils)
        else()
            target_link_libraries("${test_target}" PRIVATE TTyTk)
        endif()

        add_test(NAME "${test_target}" COMMAND "${test_target}")
        set_tests_properties("${test_target}" PROPERTIES SKIP_RETURN_CODE 77)
    endforeach()
endif()

if(TTYPACK_BUILD_DOCS)
    add_subdirectory(docs)
endif()

install(
    DIRECTORY include/
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)
install(
    FILES
        manifests/TTyTk-Manifest.yaml
        manifests/TTyUtils-Manifest.yaml
    DESTINATION "${CMAKE_INSTALL_DATADIR}/ttypack/manifests"
)
install(
    FILES
        README.md
        GUIDE.md
    DESTINATION "${CMAKE_INSTALL_DOCDIR}"
)
install(
    TARGETS TTyTk TTyUtils
    EXPORT TTyPackTargets
)
install(
    EXPORT TTyPackTargets
    FILE TTyPackTargets.cmake
    NAMESPACE TTyPack::
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/TTyPack"
)

configure_package_config_file(
    cmake/TTyPackConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/TTyPackConfig.cmake"
    INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/TTyPack"
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/TTyPackConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMinorVersion
    ARCH_INDEPENDENT
)
install(
    FILES
        "${CMAKE_CURRENT_BINARY_DIR}/TTyPackConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/TTyPackConfigVersion.cmake"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/TTyPack"
)
