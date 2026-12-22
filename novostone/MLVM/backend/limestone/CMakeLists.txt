cmake_minimum_required(VERSION 3.20)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(MLVMLimestone LANGUAGES C CXX)
  include(CTest)
  function(mlvm_limestone_add_dependency)
    set(LIMESTONE_BUILD_TESTS OFF)
    set(LIMESTONE_BUILD_TOOLS OFF)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../../limestone"
      "${CMAKE_CURRENT_BINARY_DIR}/limestone" EXCLUDE_FROM_ALL)
  endfunction()
  mlvm_limestone_add_dependency()
endif()

add_library(mlvm_limestone STATIC bridge.cpp)
add_library(MLVM::limestone ALIAS mlvm_limestone)
target_compile_features(mlvm_limestone PUBLIC cxx_std_20)
target_include_directories(mlvm_limestone PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/../../..")
target_link_libraries(mlvm_limestone PUBLIC Limestone::core)

if(BUILD_TESTING OR NOVOSTONE_BUILD_TESTS)
  add_executable(mlvm_limestone_test tests/bridge_test.cpp)
  target_link_libraries(mlvm_limestone_test PRIVATE MLVM::limestone)
  add_test(NAME mlvm_limestone COMMAND mlvm_limestone_test
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../../limestone/tests/fixtures/native-constant.isa")
endif()
