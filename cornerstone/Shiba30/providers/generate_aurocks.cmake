execute_process(COMMAND "${PERL}" "${GENERATOR}" --no-strpool "${GRAMMAR}"
  OUTPUT_FILE "${OUTPUT}" RESULT_VARIABLE status)
if(NOT status STREQUAL "0")
  file(REMOVE "${OUTPUT}")
  message(FATAL_ERROR "Aurocks failed: ${status}")
endif()
