cmake_minimum_required(VERSION 3.19)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_CURRENT_BINARY_DIR)
    message(FATAL_ERROR "Use an out-of-tree build to preserve Tria's Makefile: cmake -S . -B build")
endif()

project(Tria LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(tria_objects OBJECT tria.c)
set_target_properties(tria_objects PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(tria STATIC $<TARGET_OBJECTS:tria_objects>)
add_library(tria_shared SHARED $<TARGET_OBJECTS:tria_objects>)
set_target_properties(tria_shared PROPERTIES
    OUTPUT_NAME tria
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib")
foreach(target IN ITEMS tria tria_shared)
    target_include_directories(${target} PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
endforeach()

set(tria_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/Tria")
configure_package_config_file(cmake/TriaConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/TriaConfig.cmake"
    INSTALL_DESTINATION "${tria_package_dir}")

install(TARGETS tria tria_shared EXPORT TriaTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES tria.h tria_embed.h DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(EXPORT TriaTargets NAMESPACE Tria:: DESTINATION "${tria_package_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/TriaConfig.cmake"
    DESTINATION "${tria_package_dir}")

file(GENERATE OUTPUT "$<TARGET_FILE_DIR:tria_shared>/tria.py"
    INPUT "${CMAKE_CURRENT_SOURCE_DIR}/tria.py" TARGET tria_shared)

add_executable(demo examples/demo.c)
target_link_libraries(demo PRIVATE tria)

add_executable(tria_embed_example examples/embed.c)
target_link_libraries(tria_embed_example PRIVATE tria)

include(CTest)
if(BUILD_TESTING)
    add_executable(tria_test test.c)
    target_link_libraries(tria_test PRIVATE tria)
    add_test(NAME tria.c COMMAND tria_test
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/sum.tria")

    add_executable(tria_embed_test test_embed.c)
    target_link_libraries(tria_embed_test PRIVATE tria)
    add_test(NAME tria.embed COMMAND tria_embed_test)
    add_test(NAME tria.example.embed COMMAND tria_embed_example)

    add_test(NAME tria.example.inline COMMAND demo "12+(3+45)")
    add_test(NAME tria.example.sum COMMAND demo "12+(3+45)"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/sum.tria")
    add_test(NAME tria.example.settings COMMAND demo "port=8080, mode=dev"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/settings.tria")

    find_package(Python3 3.10 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        file(GENERATE OUTPUT "$<TARGET_FILE_DIR:tria_shared>/test_tria.py"
            INPUT "${CMAKE_CURRENT_SOURCE_DIR}/test.py" TARGET tria_shared)
        add_test(NAME tria.python COMMAND Python3::Interpreter -B
            "$<TARGET_FILE_DIR:tria_shared>/test_tria.py")
        add_test(NAME tria.example.coordinates COMMAND "${CMAKE_COMMAND}" -E env
            "PYTHONPATH=$<TARGET_FILE_DIR:tria_shared>" "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/examples/coordinates.py" "(12,-7)")
    endif()
endif()
