foreach(fixture IN ITEMS good second bad_abi duplicate missing)
  add_library(traceml_sdk_${fixture} MODULE fixture.c)
  target_link_libraries(traceml_sdk_${fixture} PRIVATE traceml_sdk_plugin)
  target_compile_definitions(traceml_sdk_${fixture} PRIVATE FIXTURE_${fixture})
  set_target_properties(traceml_sdk_${fixture} PROPERTIES
    C_STANDARD 99 C_STANDARD_REQUIRED ON C_VISIBILITY_PRESET hidden)
endforeach()
add_executable(traceml-sdk-test registry.cpp)
target_link_libraries(traceml-sdk-test PRIVATE traceml_sdk_host)
add_test(NAME traceml-sdk-registry COMMAND traceml-sdk-test
  $<TARGET_FILE:traceml_sdk_good> $<TARGET_FILE:traceml_sdk_bad_abi>
  $<TARGET_FILE:traceml_sdk_duplicate> $<TARGET_FILE:traceml_sdk_missing>
  $<TARGET_FILE:traceml_sdk_second>)
add_test(NAME traceml-sdk-cli COMMAND "${CMAKE_COMMAND}"
  "-DCLI=$<TARGET_FILE:traceml-sdk>" "-DPLUGIN=$<TARGET_FILE:traceml_sdk_good>"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/cli.cmake")
set_tests_properties(traceml-sdk-registry PROPERTIES SKIP_RETURN_CODE 77)
set_tests_properties(traceml-sdk-cli PROPERTIES
  SKIP_REGULAR_EXPRESSION "SDK CLI test not run")
