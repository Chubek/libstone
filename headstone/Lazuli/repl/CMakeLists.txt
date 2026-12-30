include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/REPLGen.cmake")

headstone_add_replgen(ilazuli ILazuli.am8 Headstone::Lazuli)
install(TARGETS ilazuli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(LAZULI_BUILD_TESTS)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME lazuli.ilazuli
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/../tests/ilazuli.py" $<TARGET_FILE:ilazuli>)
  add_test(NAME lazuli.ilazuli_pty
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/../tests/repl_pty.py" $<TARGET_FILE:ilazuli> --ilazuli)
endif()
