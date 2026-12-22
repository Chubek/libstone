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

add_library(tria_objects OBJECT tria.c tria_sdk.c tria_meta.c)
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
install(FILES tria.h tria_embed.h tria_sdk.h tria_meta.h
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(EXPORT TriaTargets NAMESPACE Tria:: DESTINATION "${tria_package_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/TriaConfig.cmake"
    DESTINATION "${tria_package_dir}")

file(GENERATE OUTPUT "$<TARGET_FILE_DIR:tria_shared>/tria.py"
    INPUT "${CMAKE_CURRENT_SOURCE_DIR}/tria.py" TARGET tria_shared)

add_executable(demo examples/demo.c)
target_link_libraries(demo PRIVATE tria)

add_executable(tria_embed_example examples/embed.c)
target_link_libraries(tria_embed_example PRIVATE tria)

add_executable(tria_evaluate_example examples/evaluate.c)
target_link_libraries(tria_evaluate_example PRIVATE tria)

add_executable(tria_meta_example examples/metagrammar.c)
target_link_libraries(tria_meta_example PRIVATE tria)

option(TRIA_BUILD_LUA "Build the Lua module if Lua 5.3 or 5.4 is available" ON)
if(TRIA_BUILD_LUA)
    find_package(Lua 5.4 EXACT QUIET)
    if(NOT LUA_FOUND)
        find_package(Lua 5.3 EXACT QUIET)
    endif()
    if(LUA_FOUND)
        add_library(tria_lua MODULE tria_lua.c)
        target_include_directories(tria_lua PRIVATE "${LUA_INCLUDE_DIR}")
        target_link_libraries(tria_lua PRIVATE tria ${LUA_LIBRARIES})
        set_target_properties(tria_lua PROPERTIES
            PREFIX ""
            OUTPUT_NAME tria
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lua")
        install(TARGETS tria_lua LIBRARY DESTINATION
            "${CMAKE_INSTALL_LIBDIR}/lua/${LUA_VERSION_MAJOR}.${LUA_VERSION_MINOR}")
    endif()
endif()

option(TRIA_BUILD_CCAMR "Build the CCAMR native library" OFF)
if(TRIA_BUILD_CCAMR)
    enable_language(CXX)
    find_path(TRIA_CCAMR_INCLUDE_DIR NAMES ccamr/callframe.hpp
        HINTS "${CMAKE_CURRENT_SOURCE_DIR}/../../headstone/CCAMR/include"
        REQUIRED)
    add_library(tria_ccamr MODULE tria_ccamr.cpp)
    target_compile_features(tria_ccamr PRIVATE cxx_std_17)
    target_include_directories(tria_ccamr PRIVATE "${TRIA_CCAMR_INCLUDE_DIR}")
    target_link_libraries(tria_ccamr PRIVATE tria)
    set_target_properties(tria_ccamr PROPERTIES
        PREFIX ""
        OUTPUT_NAME tria
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/ccamr"
        CXX_EXTENSIONS OFF)
    install(TARGETS tria_ccamr LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/ccamr")
endif()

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

    add_executable(tria_sdk_test test_sdk.c)
    target_link_libraries(tria_sdk_test PRIVATE tria)
    add_test(NAME tria.sdk COMMAND tria_sdk_test)

    if(TARGET tria_lua AND NOT CMAKE_CROSSCOMPILING)
        find_program(TRIA_LUA_EXECUTABLE NAMES
            lua${LUA_VERSION_MAJOR}.${LUA_VERSION_MINOR}
            lua${LUA_VERSION_MAJOR}${LUA_VERSION_MINOR}
            lua)
        if(TRIA_LUA_EXECUTABLE)
            execute_process(COMMAND "${TRIA_LUA_EXECUTABLE}" -e "io.write(_VERSION)"
                OUTPUT_VARIABLE tria_lua_version ERROR_QUIET)
            if(tria_lua_version STREQUAL "Lua ${LUA_VERSION_MAJOR}.${LUA_VERSION_MINOR}")
                add_test(NAME tria.lua COMMAND "${CMAKE_COMMAND}" -E env
                    "LUA_CPATH=$<TARGET_FILE_DIR:tria_lua>/?${CMAKE_SHARED_MODULE_SUFFIX};;"
                    "${TRIA_LUA_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_lua.lua")
            endif()
        endif()
    endif()

    if(TARGET tria_ccamr AND NOT CMAKE_CROSSCOMPILING)
        find_program(TRIA_CCAMR_EXECUTABLE NAMES ccamr_cli)
        if(TRIA_CCAMR_EXECUTABLE)
            add_test(NAME tria.ccamr COMMAND "${TRIA_CCAMR_EXECUTABLE}"
                --lib-path "$<TARGET_FILE_DIR:tria_ccamr>"
                "${CMAKE_CURRENT_SOURCE_DIR}/examples/ccamr.lua")
        endif()
    endif()

    add_test(NAME tria.example.inline COMMAND demo "12+(3+45)")
    add_test(NAME tria.example.sum COMMAND demo "12+(3+45)"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/sum.tria")
    add_test(NAME tria.example.settings COMMAND demo "port=8080, mode=dev"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/settings.tria")
    add_test(NAME tria.example.duration COMMAND demo "1h30m15s"
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/duration.tria")
    add_test(NAME tria.example.evaluate COMMAND tria_evaluate_example "7+(12+3)")
    add_test(NAME tria.example.metagrammar COMMAND tria_meta_example)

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
