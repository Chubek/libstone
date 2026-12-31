cmake_minimum_required(VERSION 3.20)
project(Wetstone VERSION 0.1.0 LANGUAGES CXX)
include(CTest)
include(GNUInstallDirs)
add_library(wetstone INTERFACE)
add_library(Wetstone::wetstone ALIAS wetstone)
target_compile_features(wetstone INTERFACE cxx_std_20)
target_include_directories(wetstone INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

add_library(wetstone_alias_analysis STATIC
    alias-analysis/TypeDAG.cpp
    alias-analysis/MemoryLocation.cpp
    alias-analysis/CallSite.cpp
    alias-analysis/MustMay.cpp
    alias-analysis/DependenceTypes.cpp
    alias-analysis/LoopDependenceAnalysis.cpp
    alias-analysis/DirectAnalysis.cpp
    alias-analysis/RegionBasedAnalysis.cpp)
add_library(Wetstone::alias_analysis ALIAS wetstone_alias_analysis)
set_target_properties(wetstone_alias_analysis PROPERTIES
    EXPORT_NAME alias_analysis
    POSITION_INDEPENDENT_CODE ON)
target_link_libraries(wetstone_alias_analysis PUBLIC wetstone)
# Use LibStone's checked out vendored dependencies, if available.
get_filename_component(LIBSTONE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(WETSTONE_THIRD_PARTY_DIR "${LIBSTONE_ROOT}/third_party" CACHE PATH "LibStone vendor root")
option(WETSTONE_USE_SATIE "Use third_party/satie for SAT and LIA" ON)
option(WETSTONE_USE_EQUINOX "Use third_party/equinox-ng for equality saturation" ON)
option(WETSTONE_USE_FLINTSTONE "Enable Flintstone/Firestone adapters when the sources exist" ON)
if(WETSTONE_USE_SATIE)
    set(wetstone_satie "${WETSTONE_THIRD_PARTY_DIR}/satie")
    if(TARGET satie::satie)
        target_link_libraries(wetstone INTERFACE $<BUILD_INTERFACE:satie::satie>)
    elseif(EXISTS "${wetstone_satie}/include/SatieCDCL.hpp" AND
           EXISTS "${wetstone_satie}/src/SatieMemory.cpp" AND
           EXISTS "${wetstone_satie}/third_party/memtkx/include/dommemtk/space/free_list.hpp")
        find_package(Threads REQUIRED)
        add_library(wetstone_satie_runtime STATIC "${wetstone_satie}/src/SatieMemory.cpp")
        set_target_properties(wetstone_satie_runtime PROPERTIES POSITION_INDEPENDENT_CODE ON)
        target_compile_features(wetstone_satie_runtime PUBLIC cxx_std_20)
        target_include_directories(wetstone_satie_runtime SYSTEM PUBLIC "${wetstone_satie}/include"
            PRIVATE "${wetstone_satie}/third_party/memtkx/include")
        target_link_libraries(wetstone_satie_runtime PRIVATE Threads::Threads)
        target_link_libraries(wetstone INTERFACE $<BUILD_INTERFACE:wetstone_satie_runtime>)
    endif()
endif()
if(WETSTONE_USE_EQUINOX AND EXISTS "${WETSTONE_THIRD_PARTY_DIR}/equinox-ng/EquinoxNG.hpp")
    target_include_directories(wetstone INTERFACE $<BUILD_INTERFACE:${WETSTONE_THIRD_PARTY_DIR}/equinox-ng>)
    # Wetstone uses the e-graph API, not the optional DSL layer, whose
    # utilities share names with the copy in Satie.
    target_compile_definitions(wetstone INTERFACE EQUINOXNG_DISABLE_DSLUTILS)
endif()
if(WETSTONE_USE_FLINTSTONE AND EXISTS "${LIBSTONE_ROOT}/flintstone/Flintstone.hpp")
    target_include_directories(wetstone INTERFACE
        $<BUILD_INTERFACE:${LIBSTONE_ROOT}/flintstone>
        $<BUILD_INTERFACE:${LIBSTONE_ROOT}/firestone>)
endif()
if(NOT DEFINED LIBSTONE_BUILD_TESTS)
    set(LIBSTONE_BUILD_TESTS "${BUILD_TESTING}")
endif()
option(WETSTONE_BUILD_TESTS "Build Wetstone tests" "${LIBSTONE_BUILD_TESTS}")
if(WETSTONE_BUILD_TESTS)
    foreach(test IN ITEMS core cfg domains interprocedural symbolic pointer soundness typed semantic_ir c11
                          alias_foundations alias_algorithms)
        add_executable(wetstone-${test}-test tests/test_${test}.cpp)
        if(test MATCHES "^alias_")
            target_link_libraries(wetstone-${test}-test PRIVATE Wetstone::alias_analysis)
        else()
            target_link_libraries(wetstone-${test}-test PRIVATE wetstone)
        endif()
        # The suite is assert-based; keep assertions live even in Release builds
        # (where -DNDEBUG would otherwise silently disable every check).
        if(MSVC)
            target_compile_options(wetstone-${test}-test PRIVATE /UNDEBUG)
        else()
            target_compile_options(wetstone-${test}-test PRIVATE -UNDEBUG)
        endif()
        add_test(NAME wetstone.${test} COMMAND wetstone-${test}-test)
    endforeach()
endif()
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/wetstone"
    FILES_MATCHING PATTERN "*.hpp")
install(TARGETS wetstone EXPORT WetstoneTargets)
install(TARGETS wetstone_alias_analysis EXPORT WetstoneTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(EXPORT WetstoneTargets NAMESPACE Wetstone:: DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Wetstone")
include(CMakePackageConfigHelpers)
configure_package_config_file(cmake/WetstoneConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/WetstoneConfig.cmake"
    INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Wetstone")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/WetstoneConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMajorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/WetstoneConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/WetstoneConfigVersion.cmake"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Wetstone")

add_library(wetstone_c STATIC sdk/ABI.cpp)
add_library(Wetstone::c ALIAS wetstone_c)
set_target_properties(wetstone_c PROPERTIES EXPORT_NAME c)
target_link_libraries(wetstone_c PUBLIC wetstone)
set_target_properties(wetstone_c PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_executable(wetstone_cli cli/main.cpp)
target_link_libraries(wetstone_cli PRIVATE wetstone)
set_target_properties(wetstone_cli PROPERTIES OUTPUT_NAME wetstone)
install(TARGETS wetstone_c EXPORT WetstoneTargets ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(TARGETS wetstone_cli ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES sdk/wetstone.h DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/wetstone/sdk")
if(WETSTONE_BUILD_TESTS)
    add_executable(wetstone-expansion-test tests/test_expansion.cpp)
    target_link_libraries(wetstone-expansion-test PRIVATE wetstone_c)
    if(MSVC)
        target_compile_options(wetstone-expansion-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(wetstone-expansion-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME wetstone.expansion COMMAND wetstone-expansion-test)
endif()

# Advanced profile uses exact GMP rationals. The legacy SDK remains usable
# without GMP; only consumers of Polyhedron.hpp must link its libraries.
find_path(WETSTONE_GMP_INCLUDE gmpxx.h)
find_library(WETSTONE_GMPXX_LIBRARY gmpxx)
find_library(WETSTONE_GMP_LIBRARY gmp)
if(WETSTONE_GMP_INCLUDE AND WETSTONE_GMPXX_LIBRARY AND WETSTONE_GMP_LIBRARY)
    add_library(wetstone_polyhedron INTERFACE)
    add_library(Wetstone::polyhedron ALIAS wetstone_polyhedron)
    target_link_libraries(wetstone_polyhedron INTERFACE wetstone
        "${WETSTONE_GMPXX_LIBRARY}" "${WETSTONE_GMP_LIBRARY}")
    target_include_directories(wetstone_polyhedron INTERFACE "${WETSTONE_GMP_INCLUDE}")
    set_target_properties(wetstone_polyhedron PROPERTIES EXPORT_NAME polyhedron)
    install(TARGETS wetstone_polyhedron EXPORT WetstoneTargets)
endif()
target_link_libraries(wetstone_cli PRIVATE ${CMAKE_DL_LIBS})
install(FILES sdk/plugin.h DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/wetstone/sdk")
if(UNIX)
    find_package(Threads REQUIRED)
    add_library(wetstone_native INTERFACE)
    add_library(Wetstone::native ALIAS wetstone_native)
    set_target_properties(wetstone_native PROPERTIES EXPORT_NAME native)
    target_link_libraries(wetstone_native INTERFACE wetstone Threads::Threads ${CMAKE_DL_LIBS})
    install(TARGETS wetstone_native EXPORT WetstoneTargets)
endif()
if(WETSTONE_BUILD_TESTS AND UNIX AND TARGET wetstone_polyhedron)
    find_package(Threads REQUIRED)
    # Enable C just for the native ABI fixture.
    enable_language(C)
    add_library(wetstone-test-plugin MODULE tests/plugin_fixture.c)
    add_executable(wetstone-advanced-test tests/test_advanced.cpp)
    target_link_libraries(wetstone-advanced-test PRIVATE wetstone_polyhedron Threads::Threads ${CMAKE_DL_LIBS})
    target_compile_options(wetstone-advanced-test PRIVATE -UNDEBUG)
    add_test(NAME wetstone.advanced COMMAND wetstone-advanced-test
        $<TARGET_FILE:wetstone-test-plugin> "${CMAKE_CURRENT_BINARY_DIR}/wetstone-advanced-cache")
endif()
option(WETSTONE_BUILD_CONSUMER_TESTS "Build native compiler and Henpeck integration tests" OFF)
if(WETSTONE_BUILD_TESTS AND WETSTONE_BUILD_CONSUMER_TESTS)
    add_executable(wetstone-henpeck-test tests/test_henpeck.cpp)
    target_link_libraries(wetstone-henpeck-test PRIVATE wetstone)
    if(TARGET wetstone_polyhedron)
        target_link_libraries(wetstone-henpeck-test PRIVATE wetstone_polyhedron)
        target_compile_definitions(wetstone-henpeck-test PRIVATE WETSTONE_TEST_POLY_PROOF)
    endif()
    target_include_directories(wetstone-henpeck-test PRIVATE
        "${LIBSTONE_ROOT}/firestone" "${LIBSTONE_ROOT}/headstone/SMTLIB2/include")
    add_executable(wetstone-adapters-test tests/test_adapters.cpp
        "${LIBSTONE_ROOT}/cornerstone/Amalgam8/KernIR/src/model.cpp")
    target_link_libraries(wetstone-adapters-test PRIVATE wetstone)
    target_include_directories(wetstone-adapters-test PRIVATE
        "${LIBSTONE_ROOT}/firestone"
        "${LIBSTONE_ROOT}/cornerstone/Shiba30/include"
        "${LIBSTONE_ROOT}/cornerstone/Shiba30/sdk/include"
        "${LIBSTONE_ROOT}/cornerstone/Dynamo/host/include"
        "${LIBSTONE_ROOT}/cornerstone/Amalgam8/KernIR/include"
        "${LIBSTONE_ROOT}/novostone/SequentIR/include"
        "${LIBSTONE_ROOT}/third_party/libshell/third_party/taskflow/3rd-party")
    if(MSVC)
        target_compile_options(wetstone-henpeck-test PRIVATE /UNDEBUG)
        target_compile_options(wetstone-adapters-test PRIVATE /UNDEBUG)
    else()
        target_compile_options(wetstone-henpeck-test PRIVATE -UNDEBUG)
        target_compile_options(wetstone-adapters-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME wetstone.henpeck COMMAND wetstone-henpeck-test)
    add_test(NAME wetstone.adapters COMMAND wetstone-adapters-test)
endif()
