cmake_minimum_required(VERSION 3.20)
project(ArchBE VERSION 0.1.0 LANGUAGES C CXX)
include(GNUInstallDirs)
include(CTest)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(SF "${ROOT}/third_party/sfsexp/src")
add_library(archbe_sexp STATIC
  "${SF}/cstring.c" "${SF}/event_temp.c" "${SF}/faststack.c"
  "${SF}/io.c" "${SF}/parser.c" "${SF}/sexp.c"
  "${SF}/sexp_memory.c" "${SF}/sexp_ops.c" "${SF}/sexp_vis.c")
set_target_properties(archbe_sexp PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME sexp)
target_include_directories(archbe_sexp PUBLIC
  "$<BUILD_INTERFACE:${SF}>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/archbe/vendor/sfsexp>")
add_library(archbe_sdk INTERFACE)
add_library(ArchBE::BESynth ALIAS archbe_sdk)
set_target_properties(archbe_sdk PROPERTIES EXPORT_NAME BESynth)
target_compile_features(archbe_sdk INTERFACE cxx_std_20)
target_link_libraries(archbe_sdk INTERFACE archbe_sexp ${CMAKE_DL_LIBS})
target_include_directories(archbe_sdk INTERFACE
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<BUILD_INTERFACE:${ROOT}/cornerstone/Henpeck>"
  "$<BUILD_INTERFACE:${ROOT}/firestone>"
  "$<BUILD_INTERFACE:${ROOT}/headstone/SMTLIB2/include>"
  "$<BUILD_INTERFACE:${ROOT}/third_party/equinox-ng>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/archbe/vendor/henpeck>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/archbe/vendor/firestone>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/archbe/vendor/headstone>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/archbe/vendor/equinox>")
add_subdirectory(IRSynth)
option(ARCHBE_BUILD_TESTS "Build ArchBE proof/replay tests" "${BUILD_TESTING}")
set(ARCHBE_EXTENS1BL_LIBRARY "" CACHE FILEPATH "Optional already-built Extens1bl shared library for scripting tests")
if(ARCHBE_BUILD_TESTS)
  enable_testing()
  add_test(NAME archbe.synthesis
    COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}"
      "ARCHBE_ENGINE=$<TARGET_FILE:besynth>" "ARCHBE_EXTENS1BL_LIBRARY=${ARCHBE_EXTENS1BL_LIBRARY}"
      "${Python3_EXECUTABLE}" -B -m unittest discover -s "${CMAKE_CURRENT_SOURCE_DIR}/tests")
endif()
# Public, self-contained source-compatible SDK: install the exact headers
# against which the engine was built under a private dependency namespace.
install(TARGETS archbe_sdk archbe_irsynth_sdk archbe_sexp besynth EXPORT ArchBETargets
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(EXPORT ArchBETargets NAMESPACE ArchBE:: DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/ArchBE")
install(FILES ArchBEConfig.cmake DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/ArchBE")
install(FILES include/archbe/BESynth.hpp IRSynth/include/archbe/IRSynth.hpp
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/archbe")
foreach(dir IN ITEMS Core Frontend Inductives Extraction Logics Solvers SDK Plugins Extensions Algorithms)
  install(DIRECTORY "${ROOT}/cornerstone/Henpeck/${dir}"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/archbe/vendor/henpeck" FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h" PATTERN tests EXCLUDE)
endforeach()
install(DIRECTORY "${ROOT}/firestone/libproof/" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/archbe/vendor/firestone/libproof" FILES_MATCHING PATTERN "*.hpp")
install(FILES "${ROOT}/firestone/libbignum/BigInt.hpp" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/archbe/vendor/firestone/libbignum")
install(DIRECTORY "${ROOT}/headstone/SMTLIB2/include/smtlib2" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/archbe/vendor/headstone" FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
install(FILES "${ROOT}/third_party/equinox-ng/EquinoxNG.hpp" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/archbe/vendor/equinox")
install(DIRECTORY "${SF}/" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/archbe/vendor/sfsexp" FILES_MATCHING PATTERN "*.h")
install(FILES "${ROOT}/third_party/sfsexp/LICENSE_LGPL" "${ROOT}/third_party/sfsexp/COPYING"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/archbe/licenses/sfsexp")
# The canonical installed ArchML data layout supports both imports and all
# existing native/Translate.py template sources, even without ArchML's C++
# embedding library being built.
set(DATA "${CMAKE_INSTALL_DATADIR}/archml")
set(PYROOT "${DATA}/cornerstone/ArchML")
install(DIRECTORY archbe IRSynth/python/archbe "${ROOT}/archstone/ArchML/archml" DESTINATION "${PYROOT}"
  FILES_MATCHING PATTERN "*.py" PATTERN "*.pl" PATTERN "*.c" PATTERN "*.h" PATTERN "*.c.in" PATTERN "__pycache__" EXCLUDE)
install(DIRECTORY "${ROOT}/archstone/ArchML/stdspec" DESTINATION "${PYROOT}" FILES_MATCHING PATTERN "*.arch" PATTERN "*.py")
install(FILES "${ROOT}/cornerstone/ASDL/scripts/asdl.pl" DESTINATION "${DATA}/cornerstone/ASDL/scripts")
install(FILES "${ROOT}/cornerstone/Aurocks/scripts/aurocks.pl" DESTINATION "${DATA}/cornerstone/Aurocks/scripts")
install(FILES "${ROOT}/LICENSE" DESTINATION "${DATA}")
configure_file(tools/archbe.in "${CMAKE_CURRENT_BINARY_DIR}/archbe" @ONLY)
configure_file(tools/archbe-llsynth.in "${CMAKE_CURRENT_BINARY_DIR}/archbe-llsynth" @ONLY)
configure_file(tools/irsynth.in "${CMAKE_CURRENT_BINARY_DIR}/irsynth" @ONLY)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/archbe" "${CMAKE_CURRENT_BINARY_DIR}/irsynth" "${CMAKE_CURRENT_BINARY_DIR}/archbe-llsynth" DESTINATION "${CMAKE_INSTALL_BINDIR}")
