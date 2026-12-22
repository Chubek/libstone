file(MAKE_DIRECTORY "${WORK}")
execute_process(
  COMMAND "${EMITTER}" "${LIBDSL_ROOT}" "${WORK}/mull.s" "${WORK}/typed.s" "${WORK}/generic.s"
  COMMAND_ERROR_IS_FATAL ANY)
foreach(input IN ITEMS mull typed generic)
  execute_process(
    COMMAND "${CXX}" -pthread "${WORK}/${input}.s" "${RUNTIME}" -o "${WORK}/${input}"
    COMMAND_ERROR_IS_FATAL ANY)
  execute_process(
    COMMAND "${WORK}/${input}"
    OUTPUT_VARIABLE result
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
  if(NOT result STREQUAL "42")
    message(FATAL_ERROR "${input} pipeline returned '${result}', expected 42")
  endif()
endforeach()
