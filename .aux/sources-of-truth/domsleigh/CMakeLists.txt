cmake_minimum_required(VERSION 3.16)
project(domsleigh LANGUAGES C CXX)

include(GNUInstallDirs)
find_package(Python COMPONENTS Interpreter Development.Embed REQUIRED)

add_library(domsleigh STATIC src/domsleigh/c_api.c)
add_library(domsleigh::domsleigh ALIAS domsleigh)
set_target_properties(domsleigh PROPERTIES
  POSITION_INDEPENDENT_CODE ON
  C_STANDARD 11
  C_STANDARD_REQUIRED ON)
target_include_directories(domsleigh INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_include_directories(domsleigh PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(domsleigh PUBLIC Python::Python)
target_compile_definitions(domsleigh PRIVATE
  DOMSLEIGH_PYTHON_PATH="${CMAKE_CURRENT_SOURCE_DIR}/src")
install(TARGETS domsleigh EXPORT domsleighTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES include/domsleigh.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# Header-only C++ API (DomSLEIGH.hpp): RAII wrapper over the C ABI above.
add_library(domsleigh_hpp INTERFACE)
add_library(domsleigh::domsleigh_hpp ALIAS domsleigh_hpp)
target_include_directories(domsleigh_hpp INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(domsleigh_hpp INTERFACE cxx_std_17)
target_link_libraries(domsleigh_hpp INTERFACE domsleigh::domsleigh)
install(FILES include/DomSLEIGH.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS domsleigh_hpp EXPORT domsleighTargets)

option(DOMSLEIGH_BUILD_PYTHON "Build the native Python extension" ON)
if(DOMSLEIGH_BUILD_PYTHON)
  include("${CMAKE_CURRENT_SOURCE_DIR}/../dombind/dompybind/cmake/DomPyBind.cmake")
  dompybind_add_module(_domsleigh_nb src/domsleigh/dompybind_api.cpp)
  install(TARGETS _domsleigh_nb LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
