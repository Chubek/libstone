execute_process(COMMAND "${PERL}" "${GENERATOR}" --no-strpool "${GRAMMAR}"
                OUTPUT_FILE "${OUTPUT}" COMMAND_ERROR_IS_FATAL ANY)
