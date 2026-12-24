cmake_minimum_required(VERSION 3.20)
project(Moonpie VERSION 1.0.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Compiler flags
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -march=native)
endif()

# Include directories
include_directories(${CMAKE_SOURCE_DIR}/include)

# Moonpie core library
add_library(moonpie INTERFACE)
target_include_directories(moonpie INTERFACE include)
target_include_directories(moonpie INTERFACE
    third_party/brigand/include
    third_party/frozen/include
    third_party/compile-time-regular-expressions/include
    third_party/tinyfsm/include
    third_party/xbyak
    third_party/ELFIO
)

add_executable(moonpie-igen tools/moonpie_igen.cpp)
target_link_libraries(moonpie-igen PRIVATE moonpie)
target_include_directories(moonpie-igen PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_executable(ayda tools/ayda.cpp)
target_link_libraries(ayda PRIVATE moonpie)
target_include_directories(ayda PRIVATE ${CMAKE_SOURCE_DIR}/include)

add_executable(moonpie-cli tools/moonpie.cpp)
target_link_libraries(moonpie-cli PRIVATE moonpie)
target_include_directories(moonpie-cli PRIVATE ${CMAKE_SOURCE_DIR}/include)

# Tests
enable_testing()
add_subdirectory(tests)

if(EXISTS "${CMAKE_SOURCE_DIR}/stencils/CMakeLists.txt")
    add_subdirectory(stencils)
endif()
