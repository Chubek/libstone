cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(LLSynthSolver LANGUAGES CXX)
endif()

include(GNUInstallDirs)

if(NOT TARGET Headstone::SMTLIB2)
  find_package(SMTLIB2 CONFIG QUIET)
endif()
if(NOT TARGET Headstone::SMTLIB2)
  function(llsynth_add_smtlib2)
    set(BUILD_TESTING OFF)
    set(SMTLIB2_BUILD_EXAMPLES OFF)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../../headstone/SMTLIB2"
                     "${CMAKE_CURRENT_BINARY_DIR}/smtlib2" EXCLUDE_FROM_ALL)
  endfunction()
  llsynth_add_smtlib2()
endif()

add_library(llsynth_solver SHARED SolverBridge.cpp ExternalBackend.cpp)
add_library(LLSynth::solver ALIAS llsynth_solver)
target_compile_features(llsynth_solver PRIVATE cxx_std_17)
target_link_libraries(llsynth_solver PRIVATE Headstone::SMTLIB2)
set_target_properties(llsynth_solver PROPERTIES CXX_EXTENSIONS OFF)
set_target_properties(llsynth_solver PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
if(UNIX)
  # Match the filename used in the LLSynth .extern binding.
  set_target_properties(llsynth_solver PROPERTIES PREFIX "lib" SUFFIX ".so")
endif()

add_executable(llsynth-solver SolverMain.cpp)
target_compile_features(llsynth-solver PRIVATE cxx_std_17)
target_link_libraries(llsynth-solver PRIVATE LLSynth::solver)
set_target_properties(llsynth-solver PROPERTIES CXX_EXTENSIONS OFF)
if(UNIX)
  file(RELATIVE_PATH llsynth_solver_libdir
    "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
  if(APPLE)
    set(llsynth_solver_origin "@loader_path")
  else()
    set(llsynth_solver_origin "$ORIGIN")
  endif()
  set_target_properties(llsynth-solver PROPERTIES
    INSTALL_RPATH "${llsynth_solver_origin}/${llsynth_solver_libdir}")
endif()

install(TARGETS llsynth_solver llsynth-solver
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
