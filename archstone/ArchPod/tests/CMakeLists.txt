cmake_minimum_required(VERSION 3.20)

set(THIRD_PARTY ${CMAKE_SOURCE_DIR}/third_party)

# These executables use assert() for both checks and test setup. Keep those
# expressions active in Release and RelWithDebInfo builds too.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-UNDEBUG)
endif()

# Unit tests
set(UNIT_TEST_SOURCES
    unit/test_manifest.cpp
    unit/test_compose_parser.cpp
    unit/test_dependency_graph.cpp
    unit/test_config.cpp
    unit/test_storage.cpp
    unit/test_util.cpp
    unit/test_runtime.cpp
)

foreach(test_src ${UNIT_TEST_SOURCES})
    get_filename_component(test_name ${test_src} NAME_WE)
    add_executable(${test_name} ${test_src})
    target_include_directories(${test_name}
        PRIVATE
            ${THIRD_PARTY}/nlohmann-json/include
            ${THIRD_PARTY}/yaml-cpp/include
            ${THIRD_PARTY}/tomlplusplus
            ${THIRD_PARTY}/fmtlib/include
            ${THIRD_PARTY}/spdlog/include
    )
    target_compile_features(${test_name} PRIVATE cxx_std_20)
    target_compile_definitions(${test_name} PRIVATE _GNU_SOURCE)
    target_link_libraries(${test_name} dompod_core)
    add_test(NAME ${test_name} COMMAND ${test_name})
endforeach()

# Integration tests
set(INTEGRATION_TEST_SOURCES
    integration/test_container_lifecycle.cpp
    integration/test_image_pull.cpp
    integration/test_compose.cpp
)

foreach(test_src ${INTEGRATION_TEST_SOURCES})
    get_filename_component(test_name ${test_src} NAME_WE)
    add_executable(${test_name} ${test_src})
    target_include_directories(${test_name}
        PRIVATE
            ${THIRD_PARTY}/nlohmann-json/include
            ${THIRD_PARTY}/fmtlib/include
            ${THIRD_PARTY}/spdlog/include
    )
    target_compile_features(${test_name} PRIVATE cxx_std_20)
    target_compile_definitions(${test_name} PRIVATE _GNU_SOURCE)
    target_link_libraries(${test_name} dompod_core)
    add_test(NAME ${test_name} COMMAND ${test_name})
endforeach()

add_executable(dompod_test_suite ../../tests/dompod-test-suite/test_dompod.cpp)
target_include_directories(dompod_test_suite PRIVATE
    ${CMAKE_SOURCE_DIR}/dompod/include
    ${THIRD_PARTY}/nlohmann-json/include
    ${THIRD_PARTY}/yaml-cpp/include
)
target_compile_features(dompod_test_suite PRIVATE cxx_std_20)
target_link_libraries(dompod_test_suite dompod_core)
add_test(NAME dompod_test_suite COMMAND dompod_test_suite)
