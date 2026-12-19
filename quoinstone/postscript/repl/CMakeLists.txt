if(NOT TARGET TTyPack::TTyUtils)
  function(postscript_add_ttypack)
    set(TTYPACK_BUILD_TESTS OFF)
    set(TTYPACK_BUILD_DOCS OFF)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/ttypack"
                     "${CMAKE_CURRENT_BINARY_DIR}/ttypack" EXCLUDE_FROM_ALL)
  endfunction()
  postscript_add_ttypack()
endif()

add_library(quoinstone_postscript_repl STATIC repl.cpp syntax.cpp terminal.cpp)
add_library(Quoinstone::PostscriptRepl ALIAS quoinstone_postscript_repl)
target_compile_features(quoinstone_postscript_repl PUBLIC cxx_std_17)
target_link_libraries(quoinstone_postscript_repl
  PUBLIC Quoinstone::Postscript
  PRIVATE "$<BUILD_INTERFACE:TTyPack::TTyUtils>" "$<INSTALL_INTERFACE:Threads::Threads>")
target_include_directories(quoinstone_postscript_repl PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/../../../headstone/CCAMR/include")

add_executable(quoin-ps-repl main.cpp)
target_link_libraries(quoin-ps-repl PRIVATE Quoinstone::PostscriptRepl)

if(BUILD_TESTING)
  add_executable(postscript_repl_tests repl-tests.cpp)
  target_link_libraries(postscript_repl_tests PRIVATE Quoinstone::PostscriptRepl TTyPack::TTyUtils)
  add_test(NAME postscript.repl COMMAND postscript_repl_tests)
  add_executable(postscript_workspace_sdk_test workspace-sdk-test.cpp)
  target_link_libraries(postscript_workspace_sdk_test PRIVATE Quoinstone::PostscriptRepl)
  add_test(NAME postscript.workspace_sdk COMMAND postscript_workspace_sdk_test)
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME postscript.repl_tty
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/repl-tty-test.py"
              "$<TARGET_FILE:quoin-ps-repl>" "$<TARGET_FILE:postscript_repl_tests>")
    set_tests_properties(postscript.repl_tty PROPERTIES TIMEOUT 20)
  endif()
endif()
