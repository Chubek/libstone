if(NOT DEFINED GRAPHICS_RENDER OR NOT DEFINED OUTPUT_DIR)
  message(FATAL_ERROR "Pass GRAPHICS_RENDER and OUTPUT_DIR")
endif()

file(MAKE_DIRECTORY "${OUTPUT_DIR}")
foreach(target cpu compute)
  execute_process(
    COMMAND "${GRAPHICS_RENDER}" "${target}" "${OUTPUT_DIR}/${target}.ppm"
    COMMAND_ERROR_IS_FATAL ANY)
  file(SHA256 "${OUTPUT_DIR}/${target}.ppm" sha)
  if(NOT sha STREQUAL "85508abc137abdbe0cab6d29c59216638c34bcf2896bf611f9db20216a47476e")
    message(FATAL_ERROR "${target} rendered unexpected PPM SHA-256: ${sha}")
  endif()
endforeach()
