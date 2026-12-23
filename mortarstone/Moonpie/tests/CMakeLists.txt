add_executable(moonpie_test_parser unit/test_parser.cpp)
target_link_libraries(moonpie_test_parser PRIVATE moonpie)
target_include_directories(moonpie_test_parser PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_test(NAME moonpie_test_parser COMMAND moonpie_test_parser)

add_executable(moonpie_test_papermoon unit/test_papermoon.cpp)
target_link_libraries(moonpie_test_papermoon PRIVATE moonpie)
target_include_directories(moonpie_test_papermoon PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_test(NAME moonpie_test_papermoon COMMAND moonpie_test_papermoon)

add_executable(moonpie_test_runtime unit/test_runtime.cpp)
target_link_libraries(moonpie_test_runtime PRIVATE moonpie)
target_include_directories(moonpie_test_runtime PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_test(NAME moonpie_test_runtime COMMAND moonpie_test_runtime)

add_executable(moonpie_test_runtime_enhanced unit/test_runtime_enhanced.cpp)
target_link_libraries(moonpie_test_runtime_enhanced PRIVATE moonpie)
target_include_directories(moonpie_test_runtime_enhanced PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_test(NAME moonpie_test_runtime_enhanced COMMAND moonpie_test_runtime_enhanced)

add_executable(moonpie_test_codegen unit/test_codegen.cpp)
target_link_libraries(moonpie_test_codegen PRIVATE moonpie)
target_include_directories(moonpie_test_codegen PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_test(NAME moonpie_test_codegen COMMAND moonpie_test_codegen)

add_executable(moonpie_test_stage5 unit/test_stage5.cpp)
target_link_libraries(moonpie_test_stage5 PRIVATE moonpie)
target_include_directories(moonpie_test_stage5 PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_definitions(moonpie_test_stage5 PRIVATE MOONPIE_IGEN_PATH="$<TARGET_FILE:moonpie-igen>")

add_test(NAME moonpie_test_stage5 COMMAND moonpie_test_stage5)

add_executable(moonpie_test_stage6 unit/test_stage6.cpp)
target_link_libraries(moonpie_test_stage6 PRIVATE moonpie)
target_include_directories(moonpie_test_stage6 PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_definitions(moonpie_test_stage6 PRIVATE
    AYDA_TOOL_PATH="$<TARGET_FILE:ayda>"
    MOONPIE_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
)

add_test(NAME moonpie_test_stage6 COMMAND moonpie_test_stage6)

add_executable(moonpie_test_stage7 unit/test_stage7.cpp)
target_link_libraries(moonpie_test_stage7 PRIVATE moonpie)
target_include_directories(moonpie_test_stage7 PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_definitions(moonpie_test_stage7 PRIVATE
    AYDA_TOOL_PATH="$<TARGET_FILE:ayda>"
    MOONPIE_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
)

add_test(NAME moonpie_test_stage7 COMMAND moonpie_test_stage7)

add_executable(moonpie_test_stage8 unit/test_stage8.cpp)
target_link_libraries(moonpie_test_stage8 PRIVATE moonpie)
target_include_directories(moonpie_test_stage8 PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_definitions(moonpie_test_stage8 PRIVATE
    AYDA_TOOL_PATH="$<TARGET_FILE:ayda>"
    MOONPIE_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
)

add_test(NAME moonpie_test_stage8 COMMAND moonpie_test_stage8)

add_executable(moonpie_test_stage9 unit/test_stage9.cpp)
target_link_libraries(moonpie_test_stage9 PRIVATE moonpie)
target_include_directories(moonpie_test_stage9 PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_definitions(moonpie_test_stage9 PRIVATE
    MOONPIE_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
)

add_test(NAME moonpie_test_stage9 COMMAND moonpie_test_stage9)

add_executable(moonpie_test_stage10 unit/test_stage10.cpp)
target_link_libraries(moonpie_test_stage10 PRIVATE moonpie)
target_include_directories(moonpie_test_stage10 PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_definitions(moonpie_test_stage10 PRIVATE
    MOONPIE_BUILD_ROOT="${CMAKE_BINARY_DIR}"
)

add_test(NAME moonpie_test_stage10 COMMAND moonpie_test_stage10)

add_executable(moonpie_test_stage11 unit/test_stage11.cpp)
target_link_libraries(moonpie_test_stage11 PRIVATE moonpie)
target_include_directories(moonpie_test_stage11 PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_definitions(moonpie_test_stage11 PRIVATE
    MOONPIE_BUILD_ROOT="${CMAKE_BINARY_DIR}"
)

add_test(NAME moonpie_test_stage11 COMMAND moonpie_test_stage11)

add_executable(moonpie_test_stage12 unit/test_stage12.cpp)
target_link_libraries(moonpie_test_stage12 PRIVATE moonpie)
target_include_directories(moonpie_test_stage12 PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_definitions(moonpie_test_stage12 PRIVATE
    MOONPIE_BUILD_ROOT="${CMAKE_BINARY_DIR}"
)

add_test(NAME moonpie_test_stage12 COMMAND moonpie_test_stage12)

add_executable(moonpie_test_stage13 unit/test_stage13.cpp)
target_link_libraries(moonpie_test_stage13 PRIVATE moonpie)
target_include_directories(moonpie_test_stage13 PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_definitions(moonpie_test_stage13 PRIVATE
    MOONPIE_BUILD_ROOT="${CMAKE_BINARY_DIR}"
)

add_test(NAME moonpie_test_stage13 COMMAND moonpie_test_stage13)

add_executable(moonpie_test_stage14 unit/test_stage14.cpp)
target_link_libraries(moonpie_test_stage14 PRIVATE moonpie)
target_include_directories(moonpie_test_stage14 PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_test(NAME moonpie_test_stage14 COMMAND moonpie_test_stage14)

add_executable(moonpie_test_stage15 unit/test_stage15.cpp)
target_link_libraries(moonpie_test_stage15 PRIVATE moonpie)
target_include_directories(moonpie_test_stage15 PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_test(NAME moonpie_test_stage15 COMMAND moonpie_test_stage15)

add_executable(moonpie_test_stage16 unit/test_stage16.cpp)
target_link_libraries(moonpie_test_stage16 PRIVATE moonpie)
target_include_directories(moonpie_test_stage16 PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_test(NAME moonpie_test_stage16 COMMAND moonpie_test_stage16)

add_executable(moonpie_test_stage17 unit/test_stage17.cpp)
target_link_libraries(moonpie_test_stage17 PRIVATE moonpie)
target_include_directories(moonpie_test_stage17 PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_test(NAME moonpie_test_stage17 COMMAND moonpie_test_stage17)

add_executable(moonpie_test_stage18 unit/test_stage18.cpp)
target_link_libraries(moonpie_test_stage18 PRIVATE moonpie)
target_include_directories(moonpie_test_stage18 PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_test(NAME moonpie_test_stage18 COMMAND moonpie_test_stage18)

add_executable(moonpie_test_stencils unit/test_stencils.cpp)
target_link_libraries(moonpie_test_stencils PRIVATE moonpie)
target_include_directories(moonpie_test_stencils PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_definitions(moonpie_test_stencils PRIVATE
    MOONPIE_BUILD_ROOT="${CMAKE_BINARY_DIR}"
)

add_test(NAME moonpie_test_stencils COMMAND moonpie_test_stencils)
