# Worker 4 source fragment. Owned exclusively by worker 4.
# Add sources with: target_sources(traceml PRIVATE ${TRACEML_SOURCES}/...)
# Add tests with:   add_executable(...) + add_test(...) inside
#                   if(LIMESTONE_BUILD_TESTS) ... endif()
# Do not modify any other worker's fragment or the parent CMakeLists.txt.
set(TRACEML_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/traceml")
target_sources(traceml PRIVATE "${TRACEML_SOURCES}/jit.cpp")

if(LIMESTONE_BUILD_TESTS)
  add_executable(limestone-traceml-jit-test "${TRACEML_SOURCES}/tests/jit.cpp")
  target_link_libraries(limestone-traceml-jit-test PRIVATE traceml)
  libstone_warnings(limestone-traceml-jit-test)
  add_test(NAME traceml-jit COMMAND limestone-traceml-jit-test)
endif()
