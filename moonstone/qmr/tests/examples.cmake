# Keep the guide's examples executable without introducing a Python dependency.
cmake_minimum_required(VERSION 3.20)

function(render_is template expected)
  execute_process(COMMAND "${QMR}" "${EXAMPLES}/${template}" ${ARGN}
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
  if(NOT "${status}" STREQUAL "0" OR NOT "${error}" STREQUAL "")
    message(FATAL_ERROR "${template}: render failed (${status}): ${error}")
  endif()
  if(NOT "${output}" STREQUAL "${expected}")
    message(FATAL_ERROR "${template}: expected [${expected}], got [${output}]")
  endif()
endfunction()

function(render_matches template expected_file)
  file(READ "${EXAMPLES}/expected/${expected_file}" expected)
  render_is("${template}" "${expected}" ${ARGN})
endfunction()

render_matches(greeting.qmr greeting.txt --define name=QMR)
render_matches(layout.qmr layout.html --data "${EXAMPLES}/data.json" --root "${EXAMPLES}")
render_matches(report.qmr report.txt --data "${EXAMPLES}/report.json" --codec plain)
render_matches(response.qmr response.json --data "${EXAMPLES}/report.json" --codec json)
render_matches(catalog.qmr catalog.xml --data "${EXAMPLES}/report.json" --codec xml)
render_matches(escaping.qmr escaping.html)
render_matches(whitespace.qmr whitespace.txt)

render_is(greeting.qmr "Hello, world!\n")
render_is(greeting.qmr "Hello, Ada &amp; Grace!\n" --define "name=Ada & Grace")
render_is(greeting.qmr "Hello, Override!\n"
  --define name=Override --data "${EXAMPLES}/data.json")
render_is(layout.qmr "OK\n" --data "${EXAMPLES}/data.json" --check)

file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/empty.json"
  "{\"title\":\"Empty\",\"owner\":{\"name\":\"Nobody\"},\"active\":false,\"items\":[]}")
render_is(report.qmr "Report: Empty\nStatus: paused\nOwner: Nobody\n"
  --data "${WORK}/empty.json" --codec plain)
render_is(response.qmr
  "{\n  \"title\": \"Empty\",\n  \"active\": false,\n  \"missing\": null,\n  \"items\": []\n}\n"
  --data "${WORK}/empty.json" --codec json)

execute_process(COMMAND "${QMR}" "${EXAMPLES}/greeting.qmr" --define name=QMR --max-output 4
  RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
if(NOT "${status}" STREQUAL "1" OR NOT "${output}" STREQUAL "" OR
   NOT "${error}" MATCHES "QMR_OUTPUT_LIMIT")
  message(FATAL_ERROR "expected output-limit failure, got (${status}): ${output} / ${error}")
endif()
