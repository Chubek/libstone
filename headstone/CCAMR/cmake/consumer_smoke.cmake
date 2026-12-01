# CTest helper: install the current build tree and consume Headstone::CCAMR
# from an unrelated project using only the installed package config.
foreach(var CCAMR_BUILD_DIR CCAMR_SOURCE_DIR CCAMR_PREFIX CCAMR_CONSUMER_BUILD)
  if(NOT DEFINED ${var})
    message(FATAL_ERROR "consumer_smoke.cmake: missing ${var}")
  endif()
endforeach()

file(REMOVE_RECURSE "${CCAMR_PREFIX}" "${CCAMR_CONSUMER_BUILD}")

execute_process(
  COMMAND "${CMAKE_COMMAND}" --install "${CCAMR_BUILD_DIR}" --prefix "${CCAMR_PREFIX}"
  RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "consumer_smoke: install failed (${result})")
endif()

set(configure_args
  -S "${CCAMR_SOURCE_DIR}/cmake/consumer"
  -B "${CCAMR_CONSUMER_BUILD}"
  "-DCMAKE_PREFIX_PATH=${CCAMR_PREFIX}")
if(DEFINED CCAMR_CXX_COMPILER AND NOT CCAMR_CXX_COMPILER STREQUAL "")
  list(APPEND configure_args "-DCMAKE_CXX_COMPILER=${CCAMR_CXX_COMPILER}")
endif()
if(DEFINED CCAMR_BUILD_TYPE AND NOT CCAMR_BUILD_TYPE STREQUAL "")
  list(APPEND configure_args "-DCMAKE_BUILD_TYPE=${CCAMR_BUILD_TYPE}")
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}" ${configure_args}
  RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "consumer_smoke: configure failed (${result})")
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}" --build "${CCAMR_CONSUMER_BUILD}"
  RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "consumer_smoke: build failed (${result})")
endif()

# Run outside the checkout with no external commands or Lua search paths.
set(runtime_dir "${CCAMR_CONSUMER_BUILD}/isolated-runtime")
file(MAKE_DIRECTORY "${runtime_dir}")
execute_process(
  COMMAND "${CMAKE_COMMAND}" -E env "PATH=${runtime_dir}"
    --unset=LUA54 --unset=LUA_INIT --unset=LUA_INIT_5_4
    --unset=LUA_PATH --unset=LUA_PATH_5_4 --unset=LUA_CPATH --unset=LUA_CPATH_5_4
    "${CCAMR_CONSUMER_BUILD}/ccamr_consumer"
  WORKING_DIRECTORY "${runtime_dir}"
  RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "consumer_smoke: consumer exited ${result}")
endif()
