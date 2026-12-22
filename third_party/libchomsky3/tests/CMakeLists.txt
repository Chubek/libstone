find_package(Catch2 3 REQUIRED)

enable_language(CXX)

if(NOT Catch2_FOUND)
    message(STATUS "Catch2 v3 not found - tests will be skipped")
    return()
endif()

message(STATUS "Catch2 v3 found - building tests")

list(APPEND CMAKE_MODULE_PATH
    "${Catch2_SOURCE_DIR}/extras"
    "${Catch2_DIR}"
)
include(Catch)

file(GLOB_RECURSE UNIT_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/unit/*.cpp")
file(GLOB_RECURSE FUZZ_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/*.cpp")

# Generate the expression and scope fixtures with make_dparser -i expr and -i scope.
set(CHOMSKY3_DPARSER_FIXTURE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fixtures" CACHE PATH
    "Directory containing generated DParser fixtures (expr_grammar_tables.c and scope_grammar_tables.c)")
find_path(CHOMSKY3_DPARSER_INCLUDE_DIR dparse.h)
find_library(CHOMSKY3_DPARSER_LIBRARY NAMES dparse dparser)

function(find_dparser_fixture table output)
    set(fixture "${CHOMSKY3_DPARSER_FIXTURE_DIR}/${table}.c")
    if(NOT EXISTS "${fixture}")
        message(STATUS "Skipping DParser coverage: missing ${fixture}")
    elseif(NOT CHOMSKY3_DPARSER_INCLUDE_DIR OR NOT CHOMSKY3_DPARSER_LIBRARY)
        message(STATUS "Skipping ${table} coverage: DParser headers or library not found")
    else()
        set(${output} "${fixture}" PARENT_SCOPE)
    endif()
endfunction()

function(link_dparser_fixture target fixture)
    target_sources(${target} PRIVATE "${fixture}")
    target_include_directories(${target} SYSTEM PRIVATE "${CHOMSKY3_DPARSER_INCLUDE_DIR}")
    target_link_libraries(${target} PRIVATE "${CHOMSKY3_DPARSER_LIBRARY}")
endfunction()

find_dparser_fixture(expr_grammar_tables EXPRESSION_GRAMMAR_FIXTURE)
find_dparser_fixture(scope_grammar_tables SCOPE_GRAMMAR_FIXTURE)

if(UNIT_TEST_SOURCES)
    foreach(test_source IN LISTS UNIT_TEST_SOURCES)
        get_filename_component(test_name "${test_source}" NAME_WE)
        set(test_target "chomsky3_${test_name}")
        set(fixture "")
        if(test_name STREQUAL "test_expression_grammar")
            set(fixture "${EXPRESSION_GRAMMAR_FIXTURE}")
            if(NOT fixture)
                continue()
            endif()
        elseif(test_name STREQUAL "test_scope_and_speculative")
            set(fixture "${SCOPE_GRAMMAR_FIXTURE}")
            if(NOT fixture)
                continue()
            endif()
        elseif(test_name STREQUAL "test_native_bytecode_jit" AND NOT TARGET sljit)
            continue()
        elseif(test_name STREQUAL "test_generated_c_captures" AND NOT UNIX)
            message(STATUS "Skipping ${test_name}: the compiler harness requires POSIX")
            continue()
        endif()

        add_executable(${test_target} "${test_source}")
        target_link_libraries(${test_target}
            PRIVATE
                chomsky3
                Catch2::Catch2WithMain
        )
        target_include_directories(${test_target}
            PRIVATE
                ${PROJECT_SOURCE_DIR}/include
        )
        set_target_properties(${test_target} PROPERTIES
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED YES
            CXX_EXTENSIONS NO
        )

        if(fixture)
            link_dparser_fixture(${test_target} "${fixture}")
        elseif(test_name STREQUAL "test_jit_compilation" AND TARGET sljit)
            target_include_directories(${test_target} SYSTEM PRIVATE "${SLJIT_DIR}/sljit_src")
            target_link_libraries(${test_target} PRIVATE sljit)
        endif()
        catch_discover_tests(${test_target})
    endforeach()
endif()

set(C_UNIT_TEST_SOURCES
    unit/test_embedding_plugin.c
    unit/test_regex_capture_model.c
)
if(TARGET sljit)
    list(APPEND C_UNIT_TEST_SOURCES unit/test_jit_fail_closed.c)
endif()

foreach(test_source IN LISTS C_UNIT_TEST_SOURCES)
    get_filename_component(test_name "${test_source}" NAME_WE)
    set(test_target "chomsky3_${test_name}")

    add_executable(${test_target} "${test_source}")
    if(test_name STREQUAL "test_jit_fail_closed")
        # This test supplies its own allocator for the standalone JIT backend.
        target_sources(${test_target} PRIVATE "${PROJECT_SOURCE_DIR}/src/vm/jit.c")
        target_include_directories(${test_target} PRIVATE
            "${PROJECT_SOURCE_DIR}/include"
            "${SLJIT_DIR}/sljit_src")
        target_link_libraries(${test_target} PRIVATE sljit)
    else()
        target_link_libraries(${test_target} PRIVATE chomsky3)
    endif()

    # These standalone tests use assert for both checks and test calls.
    if(MSVC)
        target_compile_options(${test_target} PRIVATE /UNDEBUG)
    else()
        target_compile_options(${test_target} PRIVATE -UNDEBUG)
    endif()
    add_test(NAME ${test_target} COMMAND ${test_target})
endforeach()

include(CheckCXXSourceCompiles)
check_cxx_source_compiles([=[
    #include <unistd.h>
    __AFL_FUZZ_INIT();
    int main() {
        __AFL_INIT();
        const unsigned char *data = __AFL_FUZZ_TESTCASE_BUF;
        if (__extension__ __AFL_LOOP(1))
            return __AFL_FUZZ_TESTCASE_LEN > 0 ? data[0] : 0;
        return 0;
    }
]=] CHOMSKY3_HAS_AFL_PERSISTENT_MODE)

if(FUZZ_TEST_SOURCES AND CHOMSKY3_HAS_AFL_PERSISTENT_MODE)
    foreach(test_source IN LISTS FUZZ_TEST_SOURCES)
        get_filename_component(test_name "${test_source}" NAME_WE)
        set(test_target "chomsky3_${test_name}")
        if(test_name STREQUAL "fuzz_grammar_actions" AND NOT EXPRESSION_GRAMMAR_FIXTURE)
            continue()
        elseif(test_name STREQUAL "fuzz_jit_compilation" AND NOT TARGET sljit)
            message(STATUS "Skipping ${test_name}: JIT is disabled")
            continue()
        endif()

        add_executable(${test_target} "${test_source}")
        target_link_libraries(${test_target} PRIVATE chomsky3)
        target_include_directories(${test_target}
            PRIVATE
                ${PROJECT_SOURCE_DIR}/include
        )
        set_target_properties(${test_target} PROPERTIES
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED YES
            CXX_EXTENSIONS NO
        )

        if(test_name STREQUAL "fuzz_grammar_actions")
            link_dparser_fixture(${test_target} "${EXPRESSION_GRAMMAR_FIXTURE}")
        endif()
        target_compile_options(${test_target} PRIVATE -O1)
        add_custom_target("fuzz_${test_target}"
            COMMAND ${test_target}
            DEPENDS ${test_target}
            COMMENT "Run AFL fuzz harness ${test_target} manually"
        )
    endforeach()
elseif(FUZZ_TEST_SOURCES)
    message(STATUS "Skipping AFL fuzz targets: configure with an AFL++ C++ compiler for persistent mode")
endif()
