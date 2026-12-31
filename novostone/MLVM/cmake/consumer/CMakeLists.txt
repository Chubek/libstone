cmake_minimum_required(VERSION 3.20)
project(MLVMInstalledConsumer LANGUAGES C CXX)

find_package(MLVM CONFIG REQUIRED NO_DEFAULT_PATH)
add_executable(mlvm_consumer consumer.c)
set_target_properties(mlvm_consumer PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF)
target_link_libraries(mlvm_consumer PRIVATE MLVM::ilkern MLVM::bekern MLVM::dialect
  MLVM::interop_lifetimes)
enable_testing()
add_test(NAME consumer COMMAND mlvm_consumer)
