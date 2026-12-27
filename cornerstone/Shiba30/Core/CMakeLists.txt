# The language-neutral profile library uses the established Shiba30 ABI.
add_library(shiba30_frontend SHARED manifest.cpp)
add_library(Shiba30::frontend ALIAS shiba30_frontend)
set_target_properties(shiba30_frontend PROPERTIES EXPORT_NAME frontend
  VERSION "${PROJECT_VERSION}" SOVERSION "${PROJECT_VERSION_MAJOR}"
  POSITION_INDEPENDENT_CODE ON CXX_EXTENSIONS OFF)
target_compile_features(shiba30_frontend PUBLIC cxx_std_20)
target_link_libraries(shiba30_frontend PUBLIC Shiba30::sdk
  PRIVATE Shiba30::providers Shiba30::extensions Shiba30::frontend_ir PkgConfig::SHIBA30_YAML)
if(TARGET Shiba30::interop)
  target_link_libraries(shiba30_frontend PRIVATE Shiba30::interop)
  target_compile_definitions(shiba30_frontend PRIVATE SHIBA30_HAS_INTEROP=1)
else()
  target_compile_definitions(shiba30_frontend PRIVATE SHIBA30_HAS_INTEROP=0)
endif()
if(TARGET nlohmann_json::nlohmann_json)
  target_link_libraries(shiba30_frontend PRIVATE nlohmann_json::nlohmann_json)
else()
  target_include_directories(shiba30_frontend SYSTEM PRIVATE "${JSON_PATH}")
endif()
if(DEFINED shiba30_loader_dir)
  set_target_properties(shiba30_frontend PROPERTIES INSTALL_RPATH "${shiba30_loader_dir}")
endif()
install(TARGETS shiba30_frontend EXPORT Shiba30Targets
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
if(SHIBA30_BUILD_CLI)
  add_executable(shiba-front main.cpp)
  target_link_libraries(shiba-front PRIVATE Shiba30::frontend)
  if(DEFINED shiba30_loader_dir)
    set_target_properties(shiba-front PROPERTIES INSTALL_RPATH "${shiba30_cli_rpath}")
  endif()
  install(TARGETS shiba-front RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()
if(SHIBA30_BUILD_TESTS)
  foreach(name IN ITEMS core pascal scheme macros manifest lexer)
    add_executable(shiba30_frontend_${name}_test "../tests/frontend_${name}.cpp")
    target_link_libraries(shiba30_frontend_${name}_test PRIVATE Shiba30::frontend Shiba30::extensions)
    target_compile_options(shiba30_frontend_${name}_test PRIVATE -UNDEBUG)
    add_test(NAME shiba.frontend.${name} COMMAND shiba30_frontend_${name}_test)
  endforeach()
  add_executable(shiba30_frontend_grammar_test ../tests/frontend_grammar.cpp)
  target_link_libraries(shiba30_frontend_grammar_test PRIVATE Shiba30::frontend Shiba30::providers)
  target_compile_options(shiba30_frontend_grammar_test PRIVATE -UNDEBUG)
  add_test(NAME shiba.frontend.grammar COMMAND shiba30_frontend_grammar_test)
  find_package(Threads REQUIRED)
  foreach(name IN ITEMS project diagnostics_products frontend_pipeline)
    add_executable(shiba30_frontend_${name}_test "../tests/${name}.cpp")
    target_link_libraries(shiba30_frontend_${name}_test PRIVATE Shiba30::frontend Threads::Threads)
    target_compile_options(shiba30_frontend_${name}_test PRIVATE -UNDEBUG)
    add_test(NAME shiba.frontend.${name} COMMAND shiba30_frontend_${name}_test)
  endforeach()
  if(SHIBA30_ENABLE_EXTERNAL_PARSERS)
    set(SHIBA30_ASDL_RUN "" CACHE FILEPATH "Actual asdl-run executable for typed AST integration tests")
    add_executable(shiba30_frontend_typed_asdl_test ../tests/frontend_typed_asdl.cpp)
    target_link_libraries(shiba30_frontend_typed_asdl_test PRIVATE Shiba30::providers)
    target_compile_options(shiba30_frontend_typed_asdl_test PRIVATE -UNDEBUG)
    if(TARGET asdl-run)
      set(shiba_asdl_run "$<TARGET_FILE:asdl-run>")
    elseif(SHIBA30_ASDL_RUN)
      set(shiba_asdl_run "${SHIBA30_ASDL_RUN}")
    endif()
    if(shiba_asdl_run)
      add_test(NAME shiba.frontend.typed_asdl COMMAND shiba30_frontend_typed_asdl_test
        "${shiba_asdl_run}" "${shiba30_repo}/cornerstone/ASDL/examples/TypedAST/Expr.asdl"
        "${shiba30_repo}/cornerstone/ASDL/examples/TypedAST/model.lua"
        "${shiba30_repo}/cornerstone/ASDL/stdlib")
    endif()
  endif()
  if(SHIBA30_BUILD_CLI)
    if(SHIBA30_ENABLE_C23 AND SHIBA30_ENABLE_LUA)
      find_package(Python3 REQUIRED COMPONENTS Interpreter)
      set(shiba_cli_fixture)
      if(TARGET shiba30_interop_fixture)
        list(APPEND shiba_cli_fixture "$<TARGET_FILE:shiba30_interop_fixture>")
      endif()
      add_test(NAME shiba.frontend.cli.products COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/../tests/frontend_products_cli.py"
        $<TARGET_FILE:shiba-front> "${CMAKE_CURRENT_SOURCE_DIR}/../Languages/LanguageX" ${shiba_cli_fixture})
    endif()
    add_test(NAME shiba.frontend.cli.language_x COMMAND shiba-front --manifest
      "${CMAKE_CURRENT_SOURCE_DIR}/../Languages/LanguageX/LanguageX.yaml"
      "${CMAKE_CURRENT_SOURCE_DIR}/../Languages/LanguageX/example.txt")
    set_tests_properties(shiba.frontend.cli.language_x PROPERTIES PASS_REGULAR_EXPRESSION "assignment")
    configure_file("../Languages/LanguageX/example.txt" "-example.txt" COPYONLY)
    add_test(NAME shiba.frontend.cli.end_options COMMAND shiba-front --manifest
      "${CMAKE_CURRENT_SOURCE_DIR}/../Languages/LanguageX/LanguageX.yaml"
      -- -example.txt)
    set_tests_properties(shiba.frontend.cli.end_options PROPERTIES
      WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}" PASS_REGULAR_EXPRESSION "assignment")
    add_test(NAME shiba.frontend.cli.language_x_ir COMMAND shiba-front --manifest
      "${CMAKE_CURRENT_SOURCE_DIR}/../Languages/LanguageX/LanguageX.yaml"
      --target graph "${CMAKE_CURRENT_SOURCE_DIR}/../Languages/LanguageX/example.txt")
    set_tests_properties(shiba.frontend.cli.language_x_ir PROPERTIES PASS_REGULAR_EXPRESSION "language_x.assign")
    add_test(NAME shiba.frontend.cli.pascal COMMAND shiba-front --profile pascal
      "${CMAKE_CURRENT_SOURCE_DIR}/../Languages/Pascal/statistics.pas")
    add_test(NAME shiba.frontend.cli.scheme COMMAND shiba-front --profile scheme
      "${CMAKE_CURRENT_SOURCE_DIR}/../Languages/Scheme/example.scm")
  endif()
endif()
install(DIRECTORY ../Languages/ DESTINATION "${CMAKE_INSTALL_DATADIR}/shiba30/languages"
  FILES_MATCHING PATTERN "*.md" PATTERN "*.pas" PATTERN "*.scm" PATTERN "*.yaml"
                 PATTERN "*.tria" PATTERN "*.lua" PATTERN "*.txt" PATTERN "*.g" PATTERN "*.yaml.example")
