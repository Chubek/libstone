add_library(chomsky3_lexer STATIC
    ../src/compiler/lexer.cpp
    ../src/compiler/simd.c
    ../src/regex/ere.c
    ../src/regex/regex_extensions.c
    ../src/util/error.c)
target_include_directories(chomsky3_lexer PUBLIC ../include)
target_compile_features(chomsky3_lexer PUBLIC cxx_std_17)

add_executable(regexppc regexppc.cpp preprocess.cpp re2c_style.cpp flex_style.cpp emitter.cpp lua.cpp)
target_compile_features(regexppc PRIVATE cxx_std_17)
target_link_libraries(regexppc PRIVATE chomsky3_lexer ${CMAKE_DL_LIBS})
target_include_directories(regexppc SYSTEM PRIVATE
    ../third_party/qamrpp/include
    ../third_party/qamrpp/third_party
    ../third_party/qamrpp/third_party/SerdeTk/include)
# Vendored interpreter headers have their own warning policy.
set_source_files_properties(lua.cpp PROPERTIES COMPILE_OPTIONS "-Wno-error")
if(REGEXPPC_BUILD_TESTS)
    enable_testing()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME regexppc_end_to_end
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration.py
            $<TARGET_FILE:regexppc> ${CMAKE_C_COMPILER} ${CMAKE_CXX_COMPILER}
            ${CMAKE_SOURCE_DIR})

    add_executable(regexppc_test_flex_section_markers
        tests/test_flex_section_markers.cpp flex_style.cpp preprocess.cpp)
    target_compile_features(regexppc_test_flex_section_markers PRIVATE cxx_std_17)
    target_include_directories(regexppc_test_flex_section_markers PRIVATE ../include)
    target_link_libraries(regexppc_test_flex_section_markers PRIVATE chomsky3_lexer)

    add_executable(regexppc_simd_skip_run_test tests/simd_skip_run_test.cpp)
    target_compile_features(regexppc_simd_skip_run_test PRIVATE cxx_std_17)
    target_include_directories(regexppc_simd_skip_run_test PRIVATE ..)
    target_include_directories(regexppc_simd_skip_run_test SYSTEM PRIVATE
        ../third_party/xsimd/include)

    foreach(test_target IN ITEMS regexppc_test_flex_section_markers regexppc_simd_skip_run_test)
        # Keep the assert-based checks active in Release builds.
        if(MSVC)
            target_compile_options(${test_target} PRIVATE /UNDEBUG)
        else()
            target_compile_options(${test_target} PRIVATE -UNDEBUG)
        endif()
        add_test(NAME ${test_target} COMMAND ${test_target})
    endforeach()
endif()
if(CHOMSKY3_INSTALL)
    install(TARGETS regexppc RUNTIME DESTINATION bin)
    install(FILES runtime.hpp DESTINATION include/regexppc)
    install(DIRECTORY ../third_party/xsimd/include/xsimd DESTINATION include)
endif()
