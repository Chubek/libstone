cmake_minimum_required(VERSION 3.20)
project(ArchML LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter Development.Embed)
option(ARCHML_BUILD_TESTS "Register the ArchML unit tests" "${LIBSTONE_BUILD_TESTS}")
if(ARCHML_BUILD_TESTS)
    enable_testing()
    add_test(NAME archml.compiler
        COMMAND Python3::Interpreter -B -m unittest discover -s tests -p test_compiler.py
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME archml.target-ir
        COMMAND Python3::Interpreter -B -m unittest discover -s tests -p test_target_ir.py
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME archml.dex
        COMMAND Python3::Interpreter -B -m unittest stdspec.dex.test_dex
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

add_library(archml_embedding STATIC embedding/ArchML.cpp)
add_library(ArchML::ArchML ALIAS archml_embedding)
set_target_properties(archml_embedding PROPERTIES
    EXPORT_NAME ArchML
    POSITION_INDEPENDENT_CODE ON
    CXX_EXTENSIONS OFF)
target_compile_features(archml_embedding PUBLIC cxx_std_17)
target_link_libraries(archml_embedding PUBLIC Python3::Python)
target_include_directories(archml_embedding PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")

set(ArchML_PACKAGE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/ArchML")
# Preserve the position of the Python package, stdspec and the canonical
# source resources copied into the generated Translate.py artifact.
set(ArchML_DATA_DIR "${CMAKE_INSTALL_DATADIR}/archml")
set(ArchML_PYTHON_DIR "${ArchML_DATA_DIR}/cornerstone/ArchML")

configure_package_config_file(embedding/ArchMLConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/ArchMLConfig.cmake"
    INSTALL_DESTINATION "${ArchML_PACKAGE_DIR}"
    PATH_VARS ArchML_PYTHON_DIR)

install(TARGETS archml_embedding EXPORT ArchMLTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(EXPORT ArchMLTargets NAMESPACE ArchML:: DESTINATION "${ArchML_PACKAGE_DIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/ArchMLConfig.cmake"
    DESTINATION "${ArchML_PACKAGE_DIR}")
install(DIRECTORY archml DESTINATION "${ArchML_PYTHON_DIR}"
    FILES_MATCHING PATTERN "*.py" PATTERN "*.pl" PATTERN "*.c" PATTERN "*.h" PATTERN "*.c.in"
    PATTERN "__pycache__" EXCLUDE)
install(DIRECTORY stdspec DESTINATION "${ArchML_PYTHON_DIR}"
    FILES_MATCHING PATTERN "*.arch" PATTERN "__pycache__" EXCLUDE)
install(FILES stdspec/dex/payloads.py DESTINATION "${ArchML_PYTHON_DIR}/stdspec/dex")
install(FILES ../../cornerstone/ASDL/scripts/asdl.pl DESTINATION "${ArchML_DATA_DIR}/cornerstone/ASDL/scripts")
install(FILES ../../cornerstone/Aurocks/scripts/aurocks.pl DESTINATION "${ArchML_DATA_DIR}/cornerstone/Aurocks/scripts")
install(FILES ../../LICENSE DESTINATION "${ArchML_DATA_DIR}")
# ArchBE owns and installs the backend generator implementation. The
# compatibility facade is installed with ArchML but resolves ArchBE only
# when the backend package is installed in the same data layout.
option(ARCHML_INSTALL_ARCHBE_COMPAT "Also install ArchBE Python backend generators (legacy standalone ArchML package)" OFF)
if(ARCHML_INSTALL_ARCHBE_COMPAT)
    install(DIRECTORY ../ArchBE/archbe ../ArchBE/IRSynth/python/archbe DESTINATION "${ArchML_PYTHON_DIR}"
        FILES_MATCHING PATTERN "*.py" PATTERN "*.pl" PATTERN "*.c" PATTERN "*.h" PATTERN "*.c.in"
        PATTERN "__pycache__" EXCLUDE)
endif()
