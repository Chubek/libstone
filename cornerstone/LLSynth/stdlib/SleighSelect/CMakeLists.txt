cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(LLSynthSleighSelect LANGUAGES C CXX)
endif()

include(GNUInstallDirs)

# Link the SLEIGH companion when the surrounding project already provides it;
# otherwise build the sibling directory so this module works standalone.
if(NOT TARGET LLSynth::sleigh)
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Sleigh"
                   "${CMAKE_CURRENT_BINARY_DIR}/Sleigh")
endif()

add_library(llsynth_sleigh_select SHARED
  src/Selection.cpp
  src/Burs.cpp
  src/Rules.cpp
  src/Sexpr.cpp
  src/Json.cpp
)
add_library(LLSynth::sleigh_select ALIAS llsynth_sleigh_select)

target_compile_features(llsynth_sleigh_select PRIVATE cxx_std_17)
target_include_directories(llsynth_sleigh_select
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
          "${CMAKE_CURRENT_SOURCE_DIR}/../Sleigh/src")
set_target_properties(llsynth_sleigh_select PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(llsynth_sleigh_select PRIVATE LLSynth::sleigh)

install(TARGETS llsynth_sleigh_select
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES include/SleighSelectApi.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
