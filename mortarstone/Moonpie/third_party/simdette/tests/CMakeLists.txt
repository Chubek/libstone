# ============================================================================
# Simdette Test CMake Configuration
# ============================================================================

cmake_minimum_required(VERSION 3.14)

# Add test executables
add_executable(test_addition test_addition.cpp)
add_executable(test_math test_math.cpp)
add_executable(test_memory_load test_memory_load.cpp)

# Include directories
target_include_directories(test_addition PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_include_directories(test_math PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_include_directories(test_memory_load PRIVATE ${CMAKE_SOURCE_DIR}/include)

# Enable C++20
target_compile_features(test_addition PRIVATE cxx_std_20)
target_compile_features(test_math PRIVATE cxx_std_20)
target_compile_features(test_memory_load PRIVATE cxx_std_20)

# Optimization for release builds
target_compile_options(test_addition PRIVATE $<$<CONFIG:Release>:-O3>)
target_compile_options(test_math PRIVATE $<$<CONFIG:Release>:-O3>)
target_compile_options(test_memory_load PRIVATE $<$<CONFIG:Release>:-O3>)

# Register tests with CTest
include(CTest)

add_test(NAME AdditionTests COMMAND test_addition)
add_test(NAME MathTests COMMAND test_math)
add_test(NAME MemoryLoadTests COMMAND test_memory_load)
