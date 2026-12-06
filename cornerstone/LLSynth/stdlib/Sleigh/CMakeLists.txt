cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(LLSynthSleigh LANGUAGES C CXX)
endif()

include(GNUInstallDirs)

add_library(llsynth_sleigh SHARED
  src/Api.cpp
  src/Lexer.cpp
  src/Preprocess.cpp
  src/Frontend.cpp
  src/DeclarationParser.cpp
  src/ConstructorParser.cpp
  src/PcodeParser.cpp
  src/Validator.cpp
  src/Assembler.cpp
  src/Serialize.cpp
)
add_library(LLSynth::sleigh ALIAS llsynth_sleigh)

target_compile_features(llsynth_sleigh PRIVATE cxx_std_17)
target_include_directories(llsynth_sleigh
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
set_target_properties(llsynth_sleigh PROPERTIES CXX_EXTENSIONS OFF)

install(TARGETS llsynth_sleigh
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES include/SleighApi.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
