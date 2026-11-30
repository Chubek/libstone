set(w6_dir "${CMAKE_CURRENT_LIST_DIR}/..")

if(LIMESTONE_BUILD_TESTS)
  add_executable(traceml-w6-tape "${w6_dir}/tests/w6_tape.cpp")
  target_link_libraries(traceml-w6-tape PRIVATE traceml)
  libstone_warnings(traceml-w6-tape)
  add_test(NAME traceml-w6-tape-differential COMMAND traceml-w6-tape)

  if(NOT CMAKE_CROSSCOMPILING)
    add_executable(traceml-w6-source "${w6_dir}/tests/w6_source.cpp")
    target_link_libraries(traceml-w6-source PRIVATE traceml)
    libstone_warnings(traceml-w6-source)
    add_test(NAME traceml-w6-source-properties COMMAND traceml-w6-source)

    set(w6_fixture "${CMAKE_CURRENT_BINARY_DIR}/traceml-w6-fixture.c")
    set(w6_cases "${CMAKE_CURRENT_BINARY_DIR}/traceml-w6-cases.h")
    add_custom_command(OUTPUT "${w6_fixture}" "${w6_cases}"
      COMMAND traceml-w6-source "${w6_fixture}" "${w6_cases}"
      DEPENDS traceml-w6-source VERBATIM)
    add_executable(traceml-w6-c99 "${w6_dir}/tests/w6_c99.c" "${w6_fixture}" "${w6_cases}")
    set_target_properties(traceml-w6-c99 PROPERTIES
      C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO LINKER_LANGUAGE C)
    target_include_directories(traceml-w6-c99 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(traceml-w6-c99 PRIVATE traceml_runtime)
    libstone_warnings(traceml-w6-c99)
    add_test(NAME traceml-w6-c99-differential COMMAND traceml-w6-c99)
  endif()
endif()

option(LIMESTONE_BUILD_TRACEML_BENCHMARK "Build the TraceML CESK benchmark" OFF)
if(LIMESTONE_BUILD_TRACEML_BENCHMARK)
  add_executable(traceml-w6-bench "${w6_dir}/bench/w6_cesk.cpp")
  target_link_libraries(traceml-w6-bench PRIVATE traceml)
  libstone_warnings(traceml-w6-bench)
endif()
