# Worker 2 source fragment. Owned exclusively by worker 2.
# Add sources with: target_sources(traceml PRIVATE ${TRACEML_SOURCES}/...)
# Add tests with:   add_executable(...) + add_test(...) inside
#                   if(LIMESTONE_BUILD_TESTS) ... endif()
# Do not modify any other worker's fragment or the parent CMakeLists.txt.
set(TRACEML_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/traceml")

if(LIMESTONE_BUILD_TESTS)
  add_executable(limestone-cesk-runtime-test "${TRACEML_SOURCES}/tests/cesk_runtime.cpp")
  target_link_libraries(limestone-cesk-runtime-test PRIVATE traceml)
  libstone_warnings(limestone-cesk-runtime-test)
  add_test(NAME traceml-cesk-runtime COMMAND limestone-cesk-runtime-test)
endif()
