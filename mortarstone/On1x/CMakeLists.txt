cmake_minimum_required(VERSION 3.20)
project(On1x LANGUAGES C)
include(../../cmake/LibstoneBuild.cmake)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(on1x_runtime STATIC
  src/arena.c src/ast.c src/interp.c src/lexer.c src/opt.c
  src/parser.c src/typecheck.c src/types.c)
target_include_directories(on1x_runtime PUBLIC include)
libstone_warnings(on1x_runtime)

add_executable(on1x src/main.c)
target_link_libraries(on1x PRIVATE on1x_runtime)
set_target_properties(on1x PROPERTIES OUTPUT_NAME sysml)
libstone_warnings(on1x)

option(ON1X_BUILD_TESTS "Build and register On1x tests" "${LIBSTONE_BUILD_TESTS}")
if(ON1X_BUILD_TESTS)
  enable_testing()
  foreach(suite IN ITEMS frontend typecheck eval opt)
    add_executable(on1x_${suite}_test tests/${suite}.c)
    target_link_libraries(on1x_${suite}_test PRIVATE on1x_runtime)
    set_target_properties(on1x_${suite}_test PROPERTIES
      OUTPUT_NAME "${suite}"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests")
    libstone_warnings(on1x_${suite}_test)
  endforeach()
  find_program(ON1X_TEST_SHELL NAMES sh REQUIRED)
  add_test(NAME on1x COMMAND "${ON1X_TEST_SHELL}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/run.sh"
    "$<TARGET_FILE:on1x>" "$<TARGET_FILE_DIR:on1x_frontend_test>")
endif()
