cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(MuLLC LANGUAGES CXX)
  include(GNUInstallDirs)
  include(CTest)
  set(FIRESTONE_BUILD_TESTS "${BUILD_TESTING}")
endif()

find_package(Threads REQUIRED)
add_library(mull_c SHARED mull.cpp)
add_library(MuLL::c ALIAS mull_c)
target_compile_features(mull_c PRIVATE cxx_std_20)
target_compile_definitions(mull_c PRIVATE MULL_C_BUILD LIBDSL_FIRESTONE=1)
target_link_libraries(mull_c PRIVATE Threads::Threads)
target_include_directories(mull_c PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
option(MULL_WITH_TILLY "Enable the Extens1bl-backed Tilly native binding" OFF)
if(MULL_WITH_TILLY)
  if(NOT TARGET Tourchstone::extens1bl)
    find_package(Extens1bl CONFIG REQUIRED)
  endif()
  target_link_libraries(mull_c PRIVATE Tourchstone::extens1bl)
  target_compile_definitions(mull_c PRIVATE MULL_WITH_TILLY)
endif()
set_target_properties(mull_c PROPERTIES OUTPUT_NAME mull EXPORT_NAME c
  VERSION 1.0.0 SOVERSION 1 CXX_EXTENSIONS OFF CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN YES)
install(TARGETS mull_c EXPORT MuLLCConfig
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES mull.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT MuLLCConfig NAMESPACE MuLL:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/MuLLC)

if(FIRESTONE_BUILD_TESTS)
  if(MULL_WITH_TILLY)
    add_executable(mull_tilly_test ../native/tilly/test.cpp)
    target_compile_features(mull_tilly_test PRIVATE cxx_std_20)
    target_link_libraries(mull_tilly_test PRIVATE Tourchstone::extens1bl)
    add_test(NAME firestone.mull.tilly COMMAND mull_tilly_test)
    set_tests_properties(firestone.mull.tilly PROPERTIES SKIP_RETURN_CODE 77)
  endif()
  enable_language(C)
  foreach(name IN ITEMS test example)
    add_executable(mull_c_${name} ${name}.c)
    target_link_libraries(mull_c_${name} PRIVATE MuLL::c)
    set_target_properties(mull_c_${name} PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    add_test(NAME firestone.mull.c.${name} COMMAND mull_c_${name}
      "${CMAKE_CURRENT_SOURCE_DIR}/../stdlib"
      "${CMAKE_CURRENT_SOURCE_DIR}/../examples/Firestone.mull")
  endforeach()
endif()
