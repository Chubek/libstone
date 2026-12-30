include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/REPLGen.cmake")
headstone_add_replgen(iccamr iccamr.am8 Headstone::CCAMR)
ccamr_quality_flags(iccamr)

if(BUILD_TESTING)
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME iccamr_repl COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/smoke.py" "$<TARGET_FILE:iccamr>")
    set_tests_properties(iccamr_repl PROPERTIES TIMEOUT 30 LABELS replgen)
  endif()
endif()
