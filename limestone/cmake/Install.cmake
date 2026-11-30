# Public API layout mirrors the source tree, including relative header includes.
set(limestone_install_targets limestone_foundation limestone_parsers limestone_satie_runtime limestone_vmweave_lua metacode
  schedrow regtl regtl_schedrow limeburg unisel limeburg_umd limeburg_infobank
  limeburg_text schedrow_text regtl_text bin2bin bin2bin_codegen bin2bin_object machineir_bridge machineir_native
  tunah tunah_unisel tunah_bin2bin tunah_stages traceml traceml_runtime exolayer vmweave wasmutils limestone_core limestone_il limestone_optimization limestone_object limestone_traceml_api limestone_selection_contracts)
foreach(target IN LISTS limestone_install_targets)
  string(REGEX REPLACE "^limestone_" "" public_name "${target}")
  set_target_properties(${target} PROPERTIES EXPORT_NAME ${public_name})
  add_library(Limestone::${public_name} ALIAS ${target})
endforeach()
list(REMOVE_ITEM limestone_install_targets traceml_runtime)
# Generated modules can deploy the pure-C runtime without compiler or pipeline artifacts.
install(TARGETS traceml_runtime EXPORT LimestoneTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT TraceMLRuntime)
install(FILES ${PROJECT_SOURCE_DIR}/traceml/runtime.h
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/traceml COMPONENT TraceMLRuntime)
# These static implementations are link dependencies, never public parser types.
list(APPEND limestone_install_targets limestone_parser_tables limestone_dparse)
if(LIMESTONE_BUILD_TOOLS)
  install(TARGETS limestone-cli limeburg-generate-specs vmweave-cli traceml-cli wasm2c wat2c wit2c wasm-disassemble
    wasm-assemble wasm-link wasm-run wasm-validate
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
install(TARGETS ${limestone_install_targets} EXPORT LimestoneTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
foreach(component IN ITEMS limestone metacode schedrow regtl limeburg unisel bin2bin tunah traceml exolayer parsers wasmutils)
  set(private_headers)
  if(component STREQUAL "traceml")
    set(private_headers PATTERN "runtime.h" EXCLUDE PATTERN "integer_ops.h" EXCLUDE
      PATTERN "primitives.hpp" EXCLUDE PATTERN "native_loop.hpp" EXCLUDE)
  elseif(component STREQUAL "wasmutils")
    set(private_headers PATTERN "CLI.hpp" EXCLUDE PATTERN "WASM-Operations.hpp" EXCLUDE
      PATTERN "WASM-SIMD.hpp" EXCLUDE)
  endif()
  install(DIRECTORY ${PROJECT_SOURCE_DIR}/${component}/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${component}
    FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h"
    PATTERN "infobank" EXCLUDE PATTERN "source" EXCLUDE PATTERN "tests" EXCLUDE
    PATTERN "tuners" EXCLUDE PATTERN "backend" EXCLUDE ${private_headers})
endforeach()
install(FILES ${PROJECT_SOURCE_DIR}/vmweave/vmweave.hpp ${PROJECT_SOURCE_DIR}/vmweave/native.hpp ${PROJECT_SOURCE_DIR}/vmweave/native.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/vmweave)
install(DIRECTORY ${PROJECT_SOURCE_DIR}/vmweave/adapters/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/vmweave/adapters
  FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp")
install(FILES ${limestone_ast_headers} DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/parsers)
install(DIRECTORY ${MLVM_EXOLANGTK_SOURCE_DIR}/include/
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/limestone/vendor/exolangtk
  FILES_MATCHING PATTERN "*.h")
install(DIRECTORY ${PROJECT_SOURCE_DIR}/metacode/infobank/ DESTINATION ${CMAKE_INSTALL_DATADIR}/limestone/infobank)
install(DIRECTORY ${PROJECT_SOURCE_DIR}/tunah/tuners/ DESTINATION ${CMAKE_INSTALL_DATADIR}/limestone/tuners)
install(DIRECTORY ${PROJECT_SOURCE_DIR}/limeburg/specs/ DESTINATION ${CMAKE_INSTALL_DATADIR}/limestone/limeburg/specs)
install(FILES ${PROJECT_SOURCE_DIR}/vmweave/vmweave.lua DESTINATION ${CMAKE_INSTALL_DATADIR}/limestone/vmweave)
install(DIRECTORY ${PROJECT_SOURCE_DIR}/vmweave/examples/ DESTINATION ${CMAKE_INSTALL_DATADIR}/limestone/vmweave/examples)
install(FILES ${PROJECT_SOURCE_DIR}/vmweave/STK-00.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone/vmweave)
install(FILES ${PROJECT_SOURCE_DIR}/wasmutils/WASM.aml DESTINATION ${CMAKE_INSTALL_DATADIR}/limestone/wasmutils)
install(FILES ${PROJECT_SOURCE_DIR}/wasmutils/WASM-Object-Link.md
  DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone/wasmutils)
install(FILES ${PROJECT_SOURCE_DIR}/README.md ${PROJECT_SOURCE_DIR}/IMPLEMENTATION.md ${PROJECT_SOURCE_DIR}/LICENSE
  DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone)
install(DIRECTORY ${PROJECT_SOURCE_DIR}/manual/
  DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone/manual
  FILES_MATCHING PATTERN "*.md")
foreach(component IN ITEMS limestone metacode/machine-ir schedrow regtl limeburg unisel bin2bin tunah traceml exolayer vmweave bindings parsers wasmutils)
  install(FILES ${PROJECT_SOURCE_DIR}/${component}/README.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone/${component})
endforeach()
install(FILES ${PROJECT_SOURCE_DIR}/traceml/EMBEDDING.md ${PROJECT_SOURCE_DIR}/traceml/REPORT.md
  DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone/traceml)
install(FILES ${PROJECT_SOURCE_DIR}/traceml/lang/TraceLambda.md
  DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone/traceml/lang)
install(FILES ${PROJECT_SOURCE_DIR}/traceml/docs/validation.md
  DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone/traceml/docs)
install(FILES ${PROJECT_SOURCE_DIR}/traceml/COORDINATION/BASELINE.md
  ${PROJECT_SOURCE_DIR}/traceml/COORDINATION/CONTRACT.md
  ${PROJECT_SOURCE_DIR}/traceml/COORDINATION/DEPENDENCIES.md
  ${PROJECT_SOURCE_DIR}/traceml/COORDINATION/STATUS.md
  ${PROJECT_SOURCE_DIR}/traceml/COORDINATION/messages.jsonl
  DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone/traceml/COORDINATION)
install(FILES ${PROJECT_SOURCE_DIR}/tunah/BENCHMARKS.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone/tunah)
install(FILES ${PROJECT_SOURCE_DIR}/bin2bin/OBJECTS.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone/bin2bin)
if(EXISTS "${MLVM_EXOLANGTK_SOURCE_DIR}/docs/manual/19_exolayer.md")
  install(FILES ${MLVM_EXOLANGTK_SOURCE_DIR}/docs/manual/19_exolayer.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone)
endif()
install(DIRECTORY ${MLVM_EXOLANGTK_SOURCE_DIR}/docs/manual/
  DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/limestone/third_party/exolangtk/docs/manual
  FILES_MATCHING PATTERN "*.md")
configure_package_config_file(${PROJECT_SOURCE_DIR}/cmake/LimestoneConfig.cmake.in
  ${PROJECT_BINARY_DIR}/LimestoneConfig.cmake INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Limestone)
write_basic_package_version_file(${PROJECT_BINARY_DIR}/LimestoneConfigVersion.cmake
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(EXPORT LimestoneTargets NAMESPACE Limestone:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Limestone)
install(FILES ${PROJECT_BINARY_DIR}/LimestoneConfig.cmake ${PROJECT_BINARY_DIR}/LimestoneConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Limestone)
