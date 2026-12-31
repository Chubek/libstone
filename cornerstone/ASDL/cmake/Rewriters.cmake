# The native custom rewrite SDK shares ASDL's installed runtime target.
# Existing embedders which only consume the schema/compiler keep their lean
# dependency graph. Standalone ASDL enables the new feature by default.
set(_asdl_rewrite_default OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_asdl_rewrite_default ON)
endif()
option(ASDL_WITH_REWRITERS "Build native AST rewrite providers" ${_asdl_rewrite_default})
if(NOT ASDL_WITH_REWRITERS)
  return()
endif()
get_filename_component(_asdl_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
if(NOT TARGET Tourchstone::extens1bl)
  find_package(Extens1bl CONFIG QUIET)
endif()
if(NOT TARGET Tourchstone::extens1bl)
  function(asdl_add_extens1bl)
    set(BUILD_TESTING OFF)
    set(EXTENS1BL_BUILD_TESTS OFF)
    add_subdirectory("${_asdl_root}/tourchstone/extens1bl" "${CMAKE_CURRENT_BINARY_DIR}/extens1bl")
  endfunction()
  asdl_add_extens1bl()
endif()
set(_sexp "${_asdl_root}/third_party/sfsexp/src")
target_sources(asdl_runtime PRIVATE src/rewrite_term.cpp src/rewrite_egraph.cpp
  src/rewrite_datalog.cpp src/rewrite_script.cpp src/rewrite_lua.cpp src/typed_ast.cpp
  "${_asdl_root}/novostone/Datalog/Datalog.cpp"
  "${_sexp}/cstring.c" "${_sexp}/event_temp.c" "${_sexp}/faststack.c"
  "${_sexp}/io.c" "${_sexp}/parser.c" "${_sexp}/sexp.c"
  "${_sexp}/sexp_memory.c" "${_sexp}/sexp_ops.c" "${_sexp}/sexp_vis.c")
target_include_directories(asdl_runtime SYSTEM PRIVATE "${_sexp}"
  "${_asdl_root}/third_party/equinox-ng" "${_asdl_root}/headstone/SMTLIB2/include")
target_include_directories(asdl_runtime PRIVATE "${_asdl_root}")
target_link_libraries(asdl_runtime PRIVATE Tourchstone::extens1bl)
target_compile_definitions(asdl_runtime PRIVATE ASDL_WITH_REWRITERS)
if(APPLE)
  set_target_properties(asdl_runtime PROPERTIES INSTALL_RPATH "@loader_path")
elseif(UNIX)
  set_target_properties(asdl_runtime PROPERTIES INSTALL_RPATH "$ORIGIN")
endif()
install(FILES REWRITERS.md egraph-provider.md datalog-provider.md script-provider.md
  DESTINATION "${CMAKE_INSTALL_DOCDIR}")
install(DIRECTORY examples/TypedAST/rewrites DESTINATION "${CMAKE_INSTALL_DOCDIR}/examples/TypedAST")
install(FILES examples/TypedAST/Expr.asdl DESTINATION "${CMAKE_INSTALL_DOCDIR}/examples/TypedAST")
if(ASDL_BUILD_TOOLS)
  add_executable(asdl-rewrite src/rewrite_cli.cpp)
  target_link_libraries(asdl-rewrite PRIVATE ASDL::runtime)
  file(RELATIVE_PATH _asdl_bin_lib "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
  if(APPLE)
    set_target_properties(asdl-rewrite PROPERTIES INSTALL_RPATH "@loader_path/${_asdl_bin_lib}")
  elseif(UNIX)
    set_target_properties(asdl-rewrite PROPERTIES INSTALL_RPATH "$ORIGIN/${_asdl_bin_lib}")
  endif()
  install(TARGETS asdl-rewrite RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()
if(ASDL_BUILD_TESTS AND NOT CMAKE_CROSSCOMPILING)
  foreach(provider term egraph datalog script typed)
    add_executable(asdl_rewrite_${provider}_test tests/rewrite_${provider}.cpp)
    target_link_libraries(asdl_rewrite_${provider}_test PRIVATE ASDL::runtime)
    add_test(NAME asdl.rewrite-${provider} COMMAND asdl_rewrite_${provider}_test)
  endforeach()
  target_link_libraries(asdl_rewrite_script_test PRIVATE Tourchstone::extens1bl)
  set_tests_properties(asdl.rewrite-script PROPERTIES SKIP_RETURN_CODE 77)
  if(ASDL_BUILD_TOOLS)
    set(_fixture "${CMAKE_CURRENT_SOURCE_DIR}/examples/TypedAST")
    foreach(provider pattern egraph datalog)
      set(_rules identity.rules)
      if(provider STREQUAL "datalog")
        set(_rules identity.datalog)
      endif()
      add_test(NAME asdl.rewrite-cli-${provider}
        COMMAND asdl-rewrite "${_fixture}/Expr.asdl" "${_fixture}/rewrites/Expr.model"
          "${_fixture}/rewrites/input.ast" ${provider} "${_fixture}/rewrites/${_rules}")
      set_tests_properties(asdl.rewrite-cli-${provider} PROPERTIES PASS_REGULAR_EXPRESSION "^[(]node expr Number integer [(]field value [(]int 42[)][)][)]")
    endforeach()
    foreach(pair "ccamr;lua" "lazuli;rb" "xtl;tcl")
      list(GET pair 0 lang)
      list(GET pair 1 suffix)
      add_test(NAME asdl.rewrite-cli-${lang}
        COMMAND "${CMAKE_COMMAND}" "-DTOOL=$<TARGET_FILE:asdl-rewrite>" "-DRUNNER=$<TARGET_FILE:asdl-run>" "-DLANG=${lang}"
          "-DSCHEMA=${_fixture}/Expr.asdl" "-DMODEL=${_fixture}/rewrites/Expr.model"
          "-DINPUT=${_fixture}/rewrites/input.ast" "-DSCRIPT=${_fixture}/rewrites/identity.${suffix}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/rewrite_cli.cmake")
      set_tests_properties(asdl.rewrite-cli-${lang} PROPERTIES SKIP_REGULAR_EXPRESSION "INTERPRETER_UNAVAILABLE")
    endforeach()
    add_test(NAME asdl.typed-rewriters COMMAND asdl-run
      --stdlib "${CMAKE_CURRENT_SOURCE_DIR}/stdlib"
      "${CMAKE_CURRENT_SOURCE_DIR}/examples/TypedAST/Expr.asdl"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/typed_rewriters.lua")
  endif()
endif()
