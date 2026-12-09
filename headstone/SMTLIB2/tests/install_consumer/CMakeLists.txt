cmake_minimum_required(VERSION 3.20)
project(SMTLIB2InstalledConsumer LANGUAGES CXX)

find_package(SMTLIB2 CONFIG REQUIRED PATHS "${TEST_PREFIX}" NO_DEFAULT_PATH)
# Do not let a leaked build/source include path make relocation appear to work.
file(REAL_PATH "${TEST_PREFIX}" prefix)
get_target_property(includes Headstone::SMTLIB2 INTERFACE_INCLUDE_DIRECTORIES)
foreach(directory IN LISTS includes)
  file(REAL_PATH "${directory}" resolved)
  cmake_path(IS_PREFIX prefix "${resolved}" NORMALIZE in_prefix)
  if(NOT in_prefix)
    message(FATAL_ERROR "SMTLIB2 exported an include path outside the moved prefix: ${directory}")
  endif()
endforeach()
get_target_property(link_libraries Headstone::SMTLIB2 INTERFACE_LINK_LIBRARIES)
if(link_libraries)
  message(FATAL_ERROR "The header-only target exported link dependencies: ${link_libraries}")
endif()

add_executable(consumer main.cpp)
set_target_properties(consumer PROPERTIES
  CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(consumer PRIVATE Headstone::SMTLIB2)

enable_testing()
# Run by absolute path so there is no need to find even the test binary on PATH.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/empty-path")
add_test(NAME consumer COMMAND "${CMAKE_COMMAND}" -E env
  "PATH=${CMAKE_CURRENT_BINARY_DIR}/empty-path" "$<TARGET_FILE:consumer>")
