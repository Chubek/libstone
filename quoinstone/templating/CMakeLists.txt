cmake_minimum_required(VERSION 3.20)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(QuointexQmrAdapter LANGUAGES C CXX)
    include(CTest)
    include(GNUInstallDirs)
    set(QMR_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
    set(QMR_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../../moonstone/qmr"
                     "${CMAKE_CURRENT_BINARY_DIR}/qmr")
endif()

if(NOT TARGET Moonstone::Qmr)
    message(FATAL_ERROR "QuoinTeX QMR adapter requires the Moonstone::Qmr target")
endif()

add_library(quointex_qmr_template STATIC qmr_template.cpp)
target_compile_features(quointex_qmr_template PUBLIC cxx_std_20)
target_include_directories(quointex_qmr_template PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(quointex_qmr_template PUBLIC Moonstone::Qmr)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND BUILD_TESTING)
    add_executable(quointex_qmr_template_tests tests/qmr_template_test.cpp)
    target_link_libraries(quointex_qmr_template_tests PRIVATE quointex_qmr_template)
    add_test(NAME quointex.qmr_template COMMAND quointex_qmr_template_tests)
endif()
