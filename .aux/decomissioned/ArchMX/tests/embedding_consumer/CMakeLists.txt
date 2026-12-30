cmake_minimum_required(VERSION 3.20)
project(ArchMLInstalledConsumer LANGUAGES CXX)

find_package(ArchML CONFIG REQUIRED)
find_package(Threads REQUIRED)
enable_testing()

add_executable(consumer consumer.cpp)
target_link_libraries(consumer PRIVATE ArchML::ArchML Threads::Threads)
configure_file(state.arch state.arch COPYONLY)
add_test(NAME archml-installed-consumer
    COMMAND consumer "${ArchML_PYTHON_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")

add_executable(host_owned host_owned.cpp)
target_link_libraries(host_owned PRIVATE ArchML::ArchML)
add_test(NAME archml-host-owned-cpython COMMAND host_owned "${ArchML_PYTHON_DIR}")
