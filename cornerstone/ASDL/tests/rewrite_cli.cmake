execute_process(COMMAND "${TOOL}" --available "${LANG}" RESULT_VARIABLE status)
if(status EQUAL 77)
  message("INTERPRETER_UNAVAILABLE")
  return()
elseif(NOT status EQUAL 0)
  message(FATAL_ERROR "Interpreter query failed: ${status}")
endif()
execute_process(COMMAND "${TOOL}" "${SCHEMA}" "${MODEL}" "${INPUT}" script "${LANG}" "${SCRIPT}"
  RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output STREQUAL "(node expr Number integer (field value (int 42)))\n")
  message(FATAL_ERROR "Script rewrite failed (${status}): ${output}${error}")
endif()

execute_process(COMMAND "${RUNNER}" --language "${LANG}" --model "${MODEL}" --input "${INPUT}" "${SCHEMA}" "${SCRIPT}"
  RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output STREQUAL "(node expr Number integer (field value (int 42)))\n")
  message(FATAL_ERROR "asdl-run Extens1bl mode failed (${status}): ${output}${error}")
endif()
