# Worker 3 source fragment. Owned exclusively by worker 3.
# Add sources with: target_sources(traceml PRIVATE ${TRACEML_SOURCES}/...)
# Add tests with:   add_executable(...) + add_test(...) inside
#                   if(LIMESTONE_BUILD_TESTS) ... endif()
# Do not modify any other worker's fragment or the parent CMakeLists.txt.
set(TRACEML_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/traceml")
target_sources(traceml PRIVATE "${TRACEML_SOURCES}/trace_ir.cpp" "${TRACEML_SOURCES}/tracer.cpp")

if(LIMESTONE_BUILD_TESTS)
  add_executable(limestone-trace-ir-test "${TRACEML_SOURCES}/tests/trace_ir.cpp")
  target_link_libraries(limestone-trace-ir-test PRIVATE traceml)
  libstone_warnings(limestone-trace-ir-test)
  add_test(NAME traceml-structured-ir COMMAND limestone-trace-ir-test)
endif()
