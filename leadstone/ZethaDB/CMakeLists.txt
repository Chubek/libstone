cmake_minimum_required(VERSION 3.16)
project(zethamem LANGUAGES C CXX)
enable_testing()

set(ZETHA_INCLUDE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/include)
set(ZETHA_THIRDPARTY_PATH ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
set(ZETHA_LEGACY_THIRDPARTY_PATH ${ZETHA_THIRDPARTY_PATH}/klyspec)
set(ZETHA_COMMON_INCLUDES
    ${ZETHA_INCLUDE_PATH}
    ${ZETHA_THIRDPARTY_PATH}
    ${ZETHA_LEGACY_THIRDPARTY_PATH}
)

option(ZETHADB_BUILD_TESTS "Build ZethaMEM unit tests" OFF)
option(ZETHADB_BUILD_FUZZ_TARGETS "Build ZethaMEM AFL++ fuzz targets" OFF)

add_library(zethamem INTERFACE)
target_include_directories(zethamem INTERFACE
    $<BUILD_INTERFACE:${ZETHA_INCLUDE_PATH}>
    $<BUILD_INTERFACE:${ZETHA_THIRDPARTY_PATH}>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(zethamem INTERFACE cxx_std_20)

add_executable(zethadb_smoke_include EXCLUDE_FROM_ALL tests/smoke_include.cpp)
target_include_directories(zethadb_smoke_include PRIVATE ${ZETHA_COMMON_INCLUDES})
set_target_properties(zethadb_smoke_include PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
)

add_executable(zetha-mem cli/ZethaMEM-CLI.cpp cli/CliKlyspecBridge.cpp)
target_include_directories(zetha-mem PRIVATE ${ZETHA_COMMON_INCLUDES})
set_target_properties(zetha-mem PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
)

add_executable(zetha-rdb cli/ZethaRDB-CLI.cpp cli/CliKlyspecBridge.cpp)
target_include_directories(zetha-rdb PRIVATE ${ZETHA_COMMON_INCLUDES})
set_target_properties(zetha-rdb PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
)

add_executable(zetha-index cli/ZethaINDEX-CLI.cpp)
target_include_directories(zetha-index PRIVATE ${ZETHA_COMMON_INCLUDES})
set_target_properties(zetha-index PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
)

add_library(tweetnacl STATIC
    third_party/tweetnacl/tweetnacl.c
    third_party/tweetnacl/randombytes.c
)
target_include_directories(tweetnacl PUBLIC ${ZETHA_THIRDPARTY_PATH}/tweetnacl)
target_link_libraries(zethadb_smoke_include PRIVATE tweetnacl)

add_executable(zetha-crypt cli/ZethaCRYPT-CLI.cpp)
target_include_directories(zetha-crypt PRIVATE ${ZETHA_COMMON_INCLUDES})
target_link_libraries(zetha-crypt PRIVATE tweetnacl)
set_target_properties(zetha-crypt PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
)

install(TARGETS
    zetha-mem
    zetha-rdb
    zetha-index
    zetha-crypt
    RUNTIME DESTINATION bin
)


if(ZETHADB_BUILD_TESTS)
    add_subdirectory(tests)
endif()

if(ZETHADB_BUILD_FUZZ_TARGETS)
    file(GLOB ZETHADB_FUZZ_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fuzz/fuzz_*.cpp"
    )
    list(FILTER ZETHADB_FUZZ_SOURCES EXCLUDE REGEX ".*/fuzz_main\\.cpp$")

    foreach(src ${ZETHADB_FUZZ_SOURCES})
        get_filename_component(target_name ${src} NAME_WE)
        add_executable(${target_name} ${src} ${CMAKE_CURRENT_SOURCE_DIR}/tests/fuzz/fuzz_main.cpp)
        target_link_libraries(${target_name} PRIVATE zethamem)
        target_include_directories(${target_name} PRIVATE ${ZETHA_COMMON_INCLUDES})
        set_target_properties(${target_name} PROPERTIES
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED ON
        )
        target_compile_options(${target_name} PRIVATE -O1 -g)
    endforeach()

    message(STATUS "Configured fuzz targets. For AFL++, configure with -DCMAKE_CXX_COMPILER=afl-clang++")
endif()
