# Worker 1 source fragment. Owned exclusively by worker 1.
set(TRACEML_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/traceml")
target_sources(traceml PRIVATE
  "${TRACEML_SOURCES}/lang/tracelambda.cpp"
  "${TRACEML_SOURCES}/lang/typecheck.cpp"
  "${TRACEML_SOURCES}/lang/lower.cpp")

if(LIMESTONE_BUILD_TESTS)
  add_executable(limestone-tracelambda-test "${TRACEML_SOURCES}/tests/trace_lambda.cpp")
  target_link_libraries(limestone-tracelambda-test PRIVATE traceml)
  libstone_warnings(limestone-tracelambda-test)
  add_test(NAME traceml-tracelambda COMMAND limestone-tracelambda-test)

  add_executable(limestone-trace-types-test "${TRACEML_SOURCES}/tests/trace_types.cpp")
  target_link_libraries(limestone-trace-types-test PRIVATE traceml)
  libstone_warnings(limestone-trace-types-test)
  add_test(NAME traceml-types COMMAND limestone-trace-types-test)
endif()
