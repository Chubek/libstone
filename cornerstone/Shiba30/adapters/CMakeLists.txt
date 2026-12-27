# The frontend adapter uses the actual MLVM registry and syntax verifier,
# not the MLVM executable/backend (nor any native code generation).
set(mlvm_root "${shiba30_repo}/novostone/MLVM")
set(tria_root "${shiba30_repo}/cornerstone/Tria")
set(firestone_root "${shiba30_repo}/firestone")
file(READ "${mlvm_root}/syntax/mlvm.tria" mlvm_grammar_source)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${mlvm_root}/syntax/mlvm.tria")
configure_file("${mlvm_root}/syntax/grammar.hpp.in"
  "${CMAKE_CURRENT_BINARY_DIR}/mlvm_syntax_grammar.hpp" @ONLY)

add_library(shiba30_frontend_ir STATIC
  "${mlvm_root}/dialect/registry.cpp"
  "${mlvm_root}/syntax/module.cpp"
  "${tria_root}/tria.c")
add_library(Shiba30::frontend_ir ALIAS shiba30_frontend_ir)
set_target_properties(shiba30_frontend_ir PROPERTIES
  EXPORT_NAME frontend_ir POSITION_INDEPENDENT_CODE ON
  C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_features(shiba30_frontend_ir PUBLIC cxx_std_20)
target_link_libraries(shiba30_frontend_ir PUBLIC Shiba30::sdk)
target_include_directories(shiba30_frontend_ir
  PRIVATE "${tria_root}" "${CMAKE_CURRENT_BINARY_DIR}"
  PUBLIC "$<BUILD_INTERFACE:${shiba30_repo}/novostone>"
         "$<BUILD_INTERFACE:${firestone_root}>"
         "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/shiba30/ir_dependencies>")

# Bundle precisely the source-level dependencies of this exported SDK target
# in a private include root, avoiding collisions with separate MLVM/Firestone
# installations. Consumers use Shiba30::frontend_ir, not absolute repo paths.
set(deps "${CMAKE_INSTALL_INCLUDEDIR}/shiba30/ir_dependencies")
install(FILES "${mlvm_root}/dialect/registry.h" "${mlvm_root}/dialect/registry.hpp"
  DESTINATION "${deps}/MLVM/dialect")
install(FILES "${mlvm_root}/syntax/module.hpp" DESTINATION "${deps}/MLVM/syntax")
foreach(header IN ITEMS Common.hpp ASTContract.hpp VisitorTemplate.hpp
                        ASTVerifier.hpp ASTSerializer.hpp ASTDeserializer.hpp)
  install(FILES "${firestone_root}/libfront/${header}" DESTINATION "${deps}/libfront")
endforeach()
foreach(header IN ITEMS Common.hpp Graph.hpp ControlFlowGraph.hpp SimpleSSAGraph.hpp)
  install(FILES "${firestone_root}/libir/${header}" DESTINATION "${deps}/libir")
endforeach()
install(TARGETS shiba30_frontend_ir EXPORT Shiba30Targets
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")

if(SHIBA30_BUILD_TESTS)
  add_executable(shiba30_frontend_ir_test ../tests/frontend_ir.cpp)
  target_link_libraries(shiba30_frontend_ir_test PRIVATE Shiba30::frontend_ir)
  add_test(NAME shiba.frontend.ir COMMAND shiba30_frontend_ir_test)
endif()
