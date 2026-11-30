target_sources(limestone_traceml_api PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../capi.cpp")

if(LIMESTONE_BUILD_TESTS)
  add_executable(limestone-traceml-tape-api-test "${CMAKE_CURRENT_LIST_DIR}/../tests/tape_api.c")
  target_link_libraries(limestone-traceml-tape-api-test PRIVATE limestone_traceml_api)
  set_target_properties(limestone-traceml-tape-api-test PROPERTIES
    LINKER_LANGUAGE CXX C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS OFF)
  libstone_warnings(limestone-traceml-tape-api-test)
  add_test(NAME traceml-tape-api COMMAND limestone-traceml-tape-api-test)

  add_executable(traceml-runtime-verify-test "${CMAKE_CURRENT_LIST_DIR}/../tests/runtime_verify.c")
  target_link_libraries(traceml-runtime-verify-test PRIVATE traceml_runtime)
  set_target_properties(traceml-runtime-verify-test PROPERTIES
    C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS OFF)
  libstone_warnings(traceml-runtime-verify-test)
  add_test(NAME traceml-runtime-verify COMMAND traceml-runtime-verify-test)
endif()
