# The adapter library deliberately contains Sandstone implementation
# dependencies privately. Public clients only include EDIR's own model.
if(NOT TARGET Sandstone::ArchML)
  function(edir_build_archml)
    # This upstream component expects the normal Libstone helper when
    # configured as a child project.
    include("${edir_repo}/cmake/LibstoneBuild.cmake")
    set(SANDSTONE_BUILD_TESTS OFF)
    set(SANDSTONE_BUILD_TOOLS OFF)
    add_subdirectory("${edir_repo}/sandstone/archml" imported-archml EXCLUDE_FROM_ALL)
  endfunction()
  edir_build_archml()
endif()
add_library(novostone_EDIRAdapters SHARED common.cpp archml.cpp simple_isa.cpp dsymspec.cpp)
add_library(Novostone::EDIRAdapters ALIAS novostone_EDIRAdapters)
target_compile_features(novostone_EDIRAdapters PUBLIC cxx_std_20)
target_link_libraries(novostone_EDIRAdapters PUBLIC Novostone::EDIR PRIVATE Sandstone::ArchML)
target_include_directories(novostone_EDIRAdapters SYSTEM PRIVATE
  "${edir_repo}/sandstone/isa"
  "${edir_repo}/sandstone/dsymspec"
  "${edir_repo}/third_party/metatk/DSLtk")
set_target_properties(novostone_EDIRAdapters PROPERTIES EXPORT_NAME EDIRAdapters
  OUTPUT_NAME edir_adapters VERSION "${PROJECT_VERSION}" SOVERSION "${PROJECT_VERSION_MAJOR}"
  POSITION_INDEPENDENT_CODE ON CXX_EXTENSIONS OFF WINDOWS_EXPORT_ALL_SYMBOLS ON)
if(APPLE)
  set_target_properties(novostone_EDIRAdapters PROPERTIES INSTALL_RPATH "@loader_path")
elseif(UNIX)
  set_target_properties(novostone_EDIRAdapters PROPERTIES INSTALL_RPATH "$ORIGIN")
endif()
edir_warnings(novostone_EDIRAdapters)
install(TARGETS novostone_EDIRAdapters EXPORT EDIRTargets
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
if(EDIR_BUILD_TOOLS)
  add_executable(edir_import import_cli.cpp)
  set_target_properties(edir_import PROPERTIES OUTPUT_NAME edir-import)
  target_link_libraries(edir_import PRIVATE Novostone::EDIRAdapters)
  edir_install_tool(edir_import)
endif()
if(EDIR_BUILD_TESTS)
  # Tests independently call both Sandstone encoder implementations and
  # compare their bytes with EDIR. The actual generated DSymspec fixture
  # is tested when the repo's host generator dependencies are present.
  add_executable(edir_test_adapters ../tests/adapters.cpp)
  target_link_libraries(edir_test_adapters PRIVATE Novostone::EDIRAdapters Sandstone::ArchML)
  target_include_directories(edir_test_adapters SYSTEM PRIVATE
    "${edir_repo}/sandstone/isa" "${edir_repo}/sandstone/dsymspec"
    "${edir_repo}/third_party/metatk/DSLtk")
  target_compile_options(edir_test_adapters PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
  find_package(Perl QUIET)
  find_package(Python3 QUIET COMPONENTS Interpreter)
  set(dsym_src "${edir_repo}/sandstone/dsymspec")
  set(llsynth "${edir_repo}/cornerstone/LLSynth/scripts/llsynth.pl")
  if(PERL_FOUND AND Python3_Interpreter_FOUND AND EXISTS "${llsynth}")
    set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
    file(MAKE_DIRECTORY "${generated}")
    add_custom_command(OUTPUT "${generated}/frontend.py"
      COMMAND "${PERL_EXECUTABLE}" "${llsynth}" --mode=interpret -T python3
        --driver-mode=library -o "${generated}/frontend.py" "${dsym_src}/DSymspec.llsynth"
      DEPENDS "${llsynth}" "${dsym_src}/DSymspec.llsynth" VERBATIM)
    add_custom_command(OUTPUT "${generated}/riscv64.i"
      COMMAND "${Python3_EXECUTABLE}" -B "${dsym_src}/dsymspec.py"
        --frontend "${generated}/frontend.py" -o "${generated}/riscv64.i"
        "${dsym_src}/stdspec/riscv64.dsymspec"
      DEPENDS "${generated}/frontend.py" "${dsym_src}/dsymspec.py"
        "${dsym_src}/dsymspec_emit.py" "${dsym_src}/stdspec/riscv64.dsymspec" VERBATIM)
    target_sources(edir_test_adapters PRIVATE "${generated}/riscv64.i")
    target_include_directories(edir_test_adapters PRIVATE "${generated}")
    target_compile_definitions(edir_test_adapters PRIVATE EDIR_TEST_REAL_DSYMSPEC=1)
  endif()
  add_test(NAME edir.adapters COMMAND edir_test_adapters
    "${edir_repo}/sandstone/archml/stdspec" "${edir_repo}/sandstone/isa")
endif()
