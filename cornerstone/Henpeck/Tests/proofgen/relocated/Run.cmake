cmake_minimum_required(VERSION 3.20)

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef suffix)
set(test_dir "${build_dir}/proofgen-relocation-${suffix}")
set(config_args)
set(ctest_config_args)
if(NOT config STREQUAL "")
  set(config_args --config "${config}")
  set(ctest_config_args -C "${config}")
endif()

execute_process(COMMAND "${CMAKE_COMMAND}" --install "${build_dir}"
  --prefix "${test_dir}/before" ${config_args} COMMAND_ERROR_IS_FATAL ANY)
file(RENAME "${test_dir}/before" "${test_dir}/after")
set(henpeck_dir "${test_dir}/after/${package_dir}")
if(NOT EXISTS "${henpeck_dir}/HenpeckConfig.cmake")
  message(FATAL_ERROR "Relocated package not found at ${henpeck_dir}")
endif()

set(dependency_args)
if(mlvm_dir)
  list(APPEND dependency_args "-DMLVM_DIR=${mlvm_dir}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -G "${generator}"
  -S "${CMAKE_CURRENT_LIST_DIR}" -B "${test_dir}/consumer"
  "-DCMAKE_CXX_COMPILER=${cxx_compiler}" "-DCMAKE_BUILD_TYPE=${config}"
  "-DCMAKE_CXX_FLAGS=${cxx_flags}" "-DHenpeck_DIR=${henpeck_dir}"
  ${dependency_args} COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${test_dir}/consumer"
  ${config_args} COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${ctest}" --test-dir "${test_dir}/consumer"
  ${ctest_config_args} --output-on-failure COMMAND_ERROR_IS_FATAL ANY)
file(REMOVE_RECURSE "${test_dir}")
