cmake_minimum_required(VERSION 3.20)
project(Polyflow VERSION 1.0.0 LANGUAGES CXX)

include(CTest)
include(CMakePackageConfigHelpers)
include(GNUInstallDirs)
find_package(Threads REQUIRED)

add_library(polyflow INTERFACE)
add_library(Polyflow::polyflow ALIAS polyflow)
target_compile_features(polyflow INTERFACE cxx_std_20)
target_include_directories(polyflow INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/polyflow>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(polyflow INTERFACE Threads::Threads)

add_executable(polyflow-monitor PolyflowExternalMonitor.cpp)
target_link_libraries(polyflow-monitor PRIVATE polyflow)

if(BUILD_TESTING)
    foreach(test IN ITEMS test_polyflow test_polyexec)
        add_executable(${test} ${test}.cpp)
        target_link_libraries(${test} PRIVATE polyflow)
    endforeach()
    add_dependencies(test_polyflow polyflow-monitor)
    add_test(NAME test_polyflow COMMAND test_polyflow $<TARGET_FILE:polyflow-monitor>)
    add_test(NAME test_polyexec COMMAND test_polyexec)
    set_tests_properties(test_polyflow test_polyexec PROPERTIES TIMEOUT 20)
endif()

set(polyflow_include_dir ${CMAKE_INSTALL_INCLUDEDIR}/polyflow)
install(FILES Polyflow.hpp Polyexec.hpp PolyflowData.hpp PolyflowDSLUtils.hpp
              PolyflowMonitor.hpp DSLUtils.hpp
        DESTINATION ${polyflow_include_dir})
install(FILES third_party/DSLUtils.hpp DESTINATION ${polyflow_include_dir}/third_party)
install(FILES third_party/Grafitt/Grafitt.hpp DESTINATION ${polyflow_include_dir}/third_party/Grafitt)
install(FILES third_party/ZethaDB/ZethaMEM.hpp third_party/ZethaDB/ZethaQUERY.hpp
        DESTINATION ${polyflow_include_dir}/third_party/ZethaDB)
install(FILES third_party/SerdeTk/SerdeTk.hpp DESTINATION ${polyflow_include_dir}/third_party/SerdeTk)
install(FILES third_party/IPCtk/IPCtk.hpp DESTINATION ${polyflow_include_dir}/third_party/IPCtk)
install(DIRECTORY third_party/matcheroni/matcheroni DESTINATION ${polyflow_include_dir}/third_party/matcheroni
        FILES_MATCHING PATTERN "*.hpp")
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/Polyflow)
install(FILES third_party/IPCtk/LICENSE
        DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/Polyflow/IPCtk)
install(FILES third_party/matcheroni/LICENSE
        DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/Polyflow/matcheroni)
install(TARGETS polyflow-monitor DESTINATION ${CMAKE_INSTALL_BINDIR})

set(polyflow_cmake_dir ${CMAKE_INSTALL_LIBDIR}/cmake/Polyflow)
install(TARGETS polyflow EXPORT PolyflowTargets)
install(EXPORT PolyflowTargets NAMESPACE Polyflow:: DESTINATION ${polyflow_cmake_dir})
configure_package_config_file(cmake/PolyflowConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/PolyflowConfig.cmake
    INSTALL_DESTINATION ${polyflow_cmake_dir})
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/PolyflowConfigVersion.cmake
    COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/PolyflowConfig.cmake
              ${CMAKE_CURRENT_BINARY_DIR}/PolyflowConfigVersion.cmake
        DESTINATION ${polyflow_cmake_dir})
