# Worker 6 source fragment. Owned exclusively by worker 6.
# Add sources with: target_sources(traceml PRIVATE ${TRACEML_SOURCES}/...)
# Add tests with:   add_executable(...) + add_test(...) inside
#                   if(LIMESTONE_BUILD_TESTS) ... endif()
# Do not modify any other worker's fragment or the parent CMakeLists.txt.
set(TRACEML_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/traceml")
