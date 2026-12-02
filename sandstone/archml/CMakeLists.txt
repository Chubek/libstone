cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(ArchML VERSION 1.0.0 LANGUAGES C CXX)
  include(../../cmake/LibstoneBuild.cmake)
  option(SANDSTONE_BUILD_TOOLS "Build ArchML CLI" ON)
  option(SANDSTONE_BUILD_TESTS "Build ArchML tests" "${BUILD_TESTING}")
endif()
include(CMakePackageConfigHelpers)
set(ARCHML_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${ARCHML_GENERATED}")
set(ARCHML_S7_DIR "${LIBSTONE_THIRD_PARTY_DIR}/S7")
libstone_require_files(ARCHML_S7_DIR s7.c s7.h)
file(CONFIGURE OUTPUT "${ARCHML_GENERATED}/mus-config.h" CONTENT [=[
#define WITH_GMP 0
#define WITH_SYSTEM_EXTRAS 0
#define WITH_C_LOADER 0
#define S7_KEEP_HOST_LOCALE 1
]=])
add_library(sandstone-archml-s7 OBJECT "${ARCHML_S7_DIR}/s7.c")
target_compile_features(sandstone-archml-s7 PRIVATE c_std_11)
target_include_directories(sandstone-archml-s7 PRIVATE "${ARCHML_GENERATED}")
set_target_properties(sandstone-archml-s7 PROPERTIES POSITION_INDEPENDENT_CODE ON)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Runtime.hpp" ARCHML_RUNTIME_SOURCE)
configure_file(targets/RuntimeSource.hpp.in "${ARCHML_GENERATED}/RuntimeSource.hpp" @ONLY)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/ArchML.scm" ARCHML_SCHEME_SOURCE)
configure_file(SchemeSource.hpp.in "${ARCHML_GENERATED}/SchemeSource.hpp" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS Runtime.hpp ArchML.scm)
add_library(sandstone-archml STATIC
  ArchML.cpp Scheme.cpp CAPI.cpp targets/Target.cpp targets/Cpp.cpp targets/Data.cpp
  $<TARGET_OBJECTS:sandstone-archml-s7>)
add_library(Sandstone::ArchML ALIAS sandstone-archml)
set_target_properties(sandstone-archml PROPERTIES EXPORT_NAME ArchML)
target_compile_features(sandstone-archml PUBLIC cxx_std_20)
set_target_properties(sandstone-archml PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(sandstone-archml
  PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
         "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/sandstone/archml>"
  PRIVATE "${ARCHML_GENERATED}" "${ARCHML_S7_DIR}")
find_package(Threads REQUIRED)
target_link_libraries(sandstone-archml PUBLIC Threads::Threads)
if(UNIX)
  target_link_libraries(sandstone-archml PRIVATE m)
endif()
libstone_warnings(sandstone-archml)
if(SANDSTONE_BUILD_TOOLS)
  add_executable(archml CLI.cpp)
  target_link_libraries(archml PRIVATE sandstone-archml)
  libstone_warnings(archml)
  install(TARGETS archml RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()
install(TARGETS sandstone-archml EXPORT ArchMLTargets ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
set(ARCHML_PACKAGE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/ArchML")
configure_package_config_file(ArchMLConfig.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/ArchMLConfig.cmake"
  INSTALL_DESTINATION "${ARCHML_PACKAGE_DIR}")
install(EXPORT ArchMLTargets NAMESPACE Sandstone:: DESTINATION "${ARCHML_PACKAGE_DIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/ArchMLConfig.cmake" DESTINATION "${ARCHML_PACKAGE_DIR}")
install(FILES ArchML.h ArchML.hpp Target.hpp Runtime.hpp
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/sandstone/archml")
install(DIRECTORY stdspec/ DESTINATION "${CMAKE_INSTALL_DATADIR}/sandstone/archml/stdspec")
install(FILES README.md ArchML.scm DESTINATION "${CMAKE_INSTALL_DATADIR}/sandstone/archml")
if(SANDSTONE_BUILD_TESTS)
  enable_testing()
  add_executable(archml-test tests/ArchMLTest.cpp tests/CAPI.c)
  target_link_libraries(archml-test PRIVATE sandstone-archml)
  target_compile_definitions(archml-test PRIVATE ARCHML_STDSPEC="${CMAKE_CURRENT_SOURCE_DIR}/stdspec")
  add_test(NAME archml-profiles COMMAND archml-test)
  if(SANDSTONE_BUILD_TOOLS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME archml-codegen COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/codegen.py" "$<TARGET_FILE:archml>"
      "${CMAKE_CXX_COMPILER}" "${CMAKE_CURRENT_SOURCE_DIR}/stdspec"
      "${CMAKE_CURRENT_BINARY_DIR}/codegen-test")
  endif()
endif()
