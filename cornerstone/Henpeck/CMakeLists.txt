cmake_minimum_required(VERSION 3.20)
project(Henpeck VERSION 0.1.0 LANGUAGES C CXX)
include(CTest)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

get_filename_component(LIBSTONE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_library(henpeck_core INTERFACE)
add_library(Henpeck::henpeck ALIAS henpeck_core)
set_target_properties(henpeck_core PROPERTIES EXPORT_NAME henpeck)
target_compile_features(henpeck_core INTERFACE cxx_std_17)
target_include_directories(henpeck_core INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
  $<BUILD_INTERFACE:${LIBSTONE_DIR}/firestone>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/henpeck>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/firestone>)
target_link_libraries(henpeck_core INTERFACE ${CMAKE_DL_LIBS})
function(hp_warnings target)
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
endfunction()
add_subdirectory(Extensions)
add_subdirectory(ChickenML)
add_subdirectory(Algorithms)
option(HENPECK_QUOINTEX_TEST "Test rendering through an installed Quoinstone SDK" OFF)
if(HENPECK_QUOINTEX_TEST)
  find_package(Quoinstone CONFIG REQUIRED)
endif()
add_executable(henpeck CLI/Main.cpp CLI/Synthesis.cpp CLI/Normalize.cpp)
target_link_libraries(henpeck PRIVATE Henpeck::algorithms Henpeck::extension_sdk)
hp_warnings(henpeck)
if(TARGET Henpeck::extension_ccamr)
  target_link_libraries(henpeck PRIVATE Henpeck::extension_ccamr)
  target_compile_definitions(henpeck PRIVATE HENPECK_WITH_CCAMR=1)
endif()
if(TARGET Henpeck::extension_xtl)
  target_link_libraries(henpeck PRIVATE Henpeck::extension_xtl)
  target_compile_definitions(henpeck PRIVATE HENPECK_WITH_XTL=1)
endif()
add_library(henpeck_embedding SHARED SDK/Embedding.cpp)
add_library(Henpeck::embedding ALIAS henpeck_embedding)
set_target_properties(henpeck_embedding PROPERTIES EXPORT_NAME embedding VERSION ${PROJECT_VERSION} SOVERSION 1 WINDOWS_EXPORT_ALL_SYMBOLS ON)
target_link_libraries(henpeck_embedding PUBLIC Henpeck::henpeck PRIVATE Henpeck::algorithms)
hp_warnings(henpeck_embedding)

if(BUILD_TESTING)
  add_executable(hp_test_algorithm_registry Tests/algorithm_registry.cpp)
  target_link_libraries(hp_test_algorithm_registry PRIVATE Henpeck::algorithms)
  hp_warnings(hp_test_algorithm_registry)
  add_test(NAME henpeck.algorithm_registry COMMAND hp_test_algorithm_registry "${CMAKE_CURRENT_SOURCE_DIR}/Stdlib/Algorithms.hen")
  add_test(NAME henpeck.algorithm_cli COMMAND henpeck check "${CMAKE_CURRENT_SOURCE_DIR}/Stdlib/Algorithms.hen")
  add_test(NAME henpeck.synthesis_cli COMMAND henpeck synth "${CMAKE_CURRENT_SOURCE_DIR}/Stdlib/Synthesis.sl")
  add_test(NAME henpeck.synthesis_joint_cli COMMAND henpeck synth-joint --height 2 "${CMAKE_CURRENT_SOURCE_DIR}/Stdlib/JointSynthesis.sl")
  add_test(NAME henpeck.synthesis_native_cli COMMAND henpeck synth-native --height 2 "${CMAKE_CURRENT_SOURCE_DIR}/Stdlib/JointSynthesis.sl")
  add_test(NAME henpeck.synthesis_x86_cli COMMAND henpeck synth-x86 --height 2 "${CMAKE_CURRENT_SOURCE_DIR}/Stdlib/WordSynthesis.sl")
  foreach(suite IN ITEMS session frontend dependent language extensions malformed temporal_wire synthesis_exhaustive synthesis_general synthesis_advanced sygus termination signed_arithmetic classical_lk normal_form fair_ctl clausification)
    add_executable(hp_test_${suite} Tests/${suite}.cpp)
    target_link_libraries(hp_test_${suite} PRIVATE Henpeck::henpeck)
    hp_warnings(hp_test_${suite})
    add_test(NAME henpeck.${suite} COMMAND hp_test_${suite})
  endforeach()
  add_executable(hp_test_embedding Tests/embedding.c)
  set_target_properties(hp_test_embedding PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(hp_test_embedding PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  target_link_libraries(hp_test_embedding PRIVATE Henpeck::embedding)
  add_test(NAME henpeck.embedding COMMAND hp_test_embedding)
  add_executable(hp_test_inductive Inductives/test_inductive.cpp)
  add_executable(hp_test_solvers Solvers/test_solvers.cpp)
  add_executable(hp_test_generators Plugins/tests/generators.cpp)
  foreach(suite IN ITEMS inductive solvers generators)
    target_link_libraries(hp_test_${suite} PRIVATE Henpeck::henpeck)
    hp_warnings(hp_test_${suite})
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
      target_compile_options(hp_test_${suite} PRIVATE -UNDEBUG)
    endif()
  endforeach()
  add_test(NAME henpeck.inductive COMMAND hp_test_inductive)
  add_test(NAME henpeck.solvers COMMAND hp_test_solvers)
  if(HENPECK_EXTENSIONS_CCAMR)
    add_test(NAME henpeck.ccamr_cli COMMAND henpeck check --ccamr extension
      "${CMAKE_CURRENT_SOURCE_DIR}/Stdlib/Auto.lua" "${CMAKE_CURRENT_SOURCE_DIR}/Stdlib/Extension.hen")
  endif()
  if(HENPECK_EXTENSIONS_XTL)
    add_test(NAME henpeck.xtl_cli COMMAND henpeck check --xtl extension
      "${CMAKE_CURRENT_SOURCE_DIR}/Stdlib/Auto.xtl" "${CMAKE_CURRENT_SOURCE_DIR}/Stdlib/Extension.hen")
  endif()
  set(HENPECK_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated-plugin-fixtures")
  add_test(NAME henpeck.generators COMMAND hp_test_generators "${HENPECK_GENERATED}")
  set_tests_properties(henpeck.generators PROPERTIES FIXTURES_SETUP henpeck_artifacts)
  if(HENPECK_QUOINTEX_TEST)
    add_executable(hp_test_quointex Plugins/tests/quointex_test.cpp)
    target_link_libraries(hp_test_quointex PRIVATE Henpeck::henpeck Quoinstone::TeX)
    target_compile_features(hp_test_quointex PRIVATE cxx_std_20)
    hp_warnings(hp_test_quointex)
    add_test(NAME henpeck.quointex COMMAND hp_test_quointex
      "${HENPECK_GENERATED}/tex/proof.tex" "${HENPECK_GENERATED}/axiom/proof.tex")
    set_tests_properties(henpeck.quointex PROPERTIES FIXTURES_REQUIRED henpeck_artifacts)
  endif()

  if(HENPECK_EXTENSIONS_CCAMR)
    add_library(hp_tria STATIC "${LIBSTONE_DIR}/cornerstone/Tria/tria.c")
    target_include_directories(hp_tria PUBLIC "${LIBSTONE_DIR}/cornerstone/Tria")
    set_target_properties(hp_tria PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    add_executable(hp_test_model Plugins/tests/model_test.cpp)
    target_link_libraries(hp_test_model PRIVATE hp_tria Henpeck::extension_ccamr)
    hp_warnings(hp_test_model)
    add_test(NAME henpeck.cc_log_model COMMAND hp_test_model
      "${HENPECK_GENERATED}/cc/grammar.tria" "${HENPECK_GENERATED}/cc/model.lua")
    set_tests_properties(henpeck.cc_log_model PROPERTIES FIXTURES_REQUIRED henpeck_artifacts)
  endif()
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    find_program(HENPECK_PERL_EXECUTABLE perl)
    if(HENPECK_PERL_EXECUTABLE)
      add_test(NAME henpeck.generated_artifacts COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/Plugins/tests/artifacts.py" "${HENPECK_GENERATED}" "${LIBSTONE_DIR}")
      set_tests_properties(henpeck.generated_artifacts PROPERTIES FIXTURES_REQUIRED henpeck_artifacts)
    endif()
    add_test(NAME henpeck.tooling COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/Tests/tooling.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/Tools/henpeck_tool.py" "$<TARGET_FILE:henpeck>")
    set_tests_properties(henpeck.tooling PROPERTIES TIMEOUT 90)
    add_test(NAME henpeck.cli COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/Tests/cli.py"
      "$<TARGET_FILE:henpeck>" "${CMAKE_CURRENT_SOURCE_DIR}")
    set(henpeck_stdlib "${CMAKE_CURRENT_SOURCE_DIR}/Stdlib")
    add_test(NAME henpeck.stdlib.arithmetic COMMAND Python3::Interpreter
      "${CMAKE_CURRENT_SOURCE_DIR}/Tests/stdlib.py" "$<TARGET_FILE:henpeck>" HOL
      "${henpeck_stdlib}/NatLaws.hen" "${henpeck_stdlib}/IntegerLaws.hen")
    add_test(NAME henpeck.stdlib.constructive_logic COMMAND Python3::Interpreter
      "${CMAKE_CURRENT_SOURCE_DIR}/Tests/stdlib.py" "$<TARGET_FILE:henpeck>" IHOL
      "${henpeck_stdlib}/ConstructiveLogic.hen")
    add_test(NAME henpeck.stdlib.dependent COMMAND Python3::Interpreter
      "${CMAKE_CURRENT_SOURCE_DIR}/Tests/stdlib.py" "$<TARGET_FILE:henpeck>" DTT
      "${henpeck_stdlib}/DependentLaws.hdt")
    if(HENPECK_CHICKENML_PARSER)
      add_test(NAME henpeck.stdlib.chicken_collections COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/chicken_collections.py" --parser "${HENPECK_CHICKENML_PARSER}")
    endif()
    if(UNIX AND HENPECK_CHICKENML_PARSER)
      add_test(NAME henpeck.stdlib.chicken_logic COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/chicken_logic.py"
        "$<TARGET_FILE:henpeck>" "${HENPECK_CHICKENML_PARSER}")
      add_executable(hp_test_chicken_host Tests/chicken_host.cpp)
      target_link_libraries(hp_test_chicken_host PRIVATE Henpeck::henpeck)
      hp_warnings(hp_test_chicken_host)
      add_test(NAME henpeck.chicken_host COMMAND hp_test_chicken_host
        "${CMAKE_CURRENT_SOURCE_DIR}/ChickenML/chickenml.py" "${HENPECK_CHICKENML_PARSER}"
        "${CMAKE_CURRENT_SOURCE_DIR}/ChickenML/examples/tactics.sml")
      add_test(NAME henpeck.chicken_cli COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/Tests/chicken_cli.py"
        "$<TARGET_FILE:henpeck>" "${CMAKE_CURRENT_SOURCE_DIR}" "${HENPECK_CHICKENML_PARSER}")
    endif()
  endif()
endif()

# Self-contained installed headers: the shared LibProof/BigInt headers are
# vendored from this exact Libstone checkout, not a divergent kernel.
install(TARGETS henpeck_core henpeck_algorithms henpeck_embedding EXPORT HenpeckTargets
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS henpeck chicken-replay RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
foreach(dir IN ITEMS Core Frontend Inductives Extraction Logics Solvers SDK Plugins Extensions ChickenML Algorithms)
  install(DIRECTORY "${dir}" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/henpeck"
    FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h" PATTERN tests EXCLUDE PATTERN examples EXCLUDE)
endforeach()
install(DIRECTORY "${LIBSTONE_DIR}/firestone/libproof/" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/firestone/libproof"
  FILES_MATCHING PATTERN "*.hpp" PATTERN tools EXCLUDE)
install(FILES "${LIBSTONE_DIR}/firestone/libbignum/BigInt.hpp" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/firestone/libbignum")
install(PROGRAMS Tools/henpeck_tool.py DESTINATION "${CMAKE_INSTALL_BINDIR}" RENAME henpeck-tool)
install(PROGRAMS ChickenML/chickenml.py DESTINATION "${CMAKE_INSTALL_DATADIR}/henpeck/ChickenML")
install(DIRECTORY ChickenML/examples DESTINATION "${CMAKE_INSTALL_DATADIR}/henpeck/ChickenML"
  FILES_MATCHING PATTERN "*.sml")
if(TARGET chickenml-sml-parser)
  install(TARGETS chickenml-sml-parser RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
install(DIRECTORY Stdlib DESTINATION "${CMAKE_INSTALL_DATADIR}/henpeck")
install(EXPORT HenpeckTargets NAMESPACE Henpeck:: DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Henpeck")
configure_package_config_file(cmake/HenpeckConfig.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/HenpeckConfig.cmake"
  INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Henpeck")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/HenpeckConfigVersion.cmake"
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/HenpeckConfig.cmake" "${CMAKE_CURRENT_BINARY_DIR}/HenpeckConfigVersion.cmake"
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Henpeck")
