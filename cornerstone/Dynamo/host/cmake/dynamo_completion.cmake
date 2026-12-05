# ---------------------------------------------------------------------------
# dynamo_completion.cmake — targets delivered by the completion round
# (P0 correctness baseline + P1 strict-schedule milestone).
#
# Included once from host/CMakeLists.txt inside its `if(BUILD_TESTING)` section.
# Every block is guarded by EXISTS so that a partial tree still configures.
#
# Ownership note: this fragment is maintained by the integrator. Workers drop
# their proposed registration in the round blackboard's pending-cmake/ and never
# edit host/CMakeLists.txt themselves.
# ---------------------------------------------------------------------------

set(_dc_src "${CMAKE_CURRENT_SOURCE_DIR}")

# P0 item 2 — width discipline (O-9). Header-only.
if(EXISTS "${_dc_src}/tests/width_discipline_test.cpp")
  add_executable(dynamo-width-discipline-test tests/width_discipline_test.cpp)
  target_include_directories(dynamo-width-discipline-test PRIVATE "${_dc_src}/include")
  target_compile_features(dynamo-width-discipline-test PRIVATE cxx_std_20)
  add_test(NAME dynamo.width-discipline COMMAND dynamo-width-discipline-test)
  set_tests_properties(dynamo.width-discipline PROPERTIES TIMEOUT 180)
endif()

# P0 item 3 — raw input hardening. Needs ldynamo + jsoncpp (SSA serializer).
if(EXISTS "${_dc_src}/tests/input_hardening_test.cpp")
  add_executable(dynamo-input-hardening-test tests/input_hardening_test.cpp)
  target_link_libraries(dynamo-input-hardening-test PRIVATE ldynamo PkgConfig::JsonCpp)
  target_compile_definitions(dynamo-input-hardening-test PRIVATE
    DYNAMO_INPUT_CORPUS_DIR="${_dc_src}/tests/input_hardening_corpus")
  add_test(NAME dynamo.input-hardening
           COMMAND dynamo-input-hardening-test "${_dc_src}/tests/input_hardening_corpus")
  set_tests_properties(dynamo.input-hardening PROPERTIES TIMEOUT 120)
endif()

# P0 item 4 — replay-scheme cross-check. Header-only (pipeline.hpp).
if(EXISTS "${_dc_src}/tests/replay_crosscheck_test.cpp")
  add_executable(dynamo-replay-crosscheck-test tests/replay_crosscheck_test.cpp)
  target_include_directories(dynamo-replay-crosscheck-test PRIVATE "${_dc_src}/include")
  target_compile_features(dynamo-replay-crosscheck-test PRIVATE cxx_std_20)
  add_test(NAME dynamo.replay-crosscheck COMMAND dynamo-replay-crosscheck-test)
  set_tests_properties(dynamo.replay-crosscheck PROPERTIES TIMEOUT 300)
endif()

# P0 item 5 — randomised differential + fuzz harness. Header-only.
if(EXISTS "${_dc_src}/tests/randomized_differential_test.cpp")
  add_executable(dynamo-randomized-differential-test tests/randomized_differential_test.cpp)
  target_include_directories(dynamo-randomized-differential-test PRIVATE "${_dc_src}/include")
  target_compile_features(dynamo-randomized-differential-test PRIVATE cxx_std_20)
  add_test(NAME dynamo.randomized-differential
           COMMAND dynamo-randomized-differential-test --cases 100000)
  set_tests_properties(dynamo.randomized-differential PROPERTIES TIMEOUT 120)
endif()

# P0 item 2 follow-up — strict JSON/version ingestion for the semantic model.
if(EXISTS "${_dc_src}/tests/semantic_json_strict_test.cpp")
  add_executable(dynamo-semantic-json-strict-test tests/semantic_json_strict_test.cpp)
  target_include_directories(dynamo-semantic-json-strict-test PRIVATE "${_dc_src}/include")
  target_compile_features(dynamo-semantic-json-strict-test PRIVATE cxx_std_20)
  add_test(NAME dynamo.semantic-json-strict
           COMMAND dynamo-semantic-json-strict-test "${_dc_src}/../examples")
  set_tests_properties(dynamo.semantic-json-strict PROPERTIES TIMEOUT 120)
endif()

# P1 item 1 — strict schedule through the public driver.
if(TARGET dynamo-execute-project AND EXISTS "${_dc_src}/tests/strict_driver_cli.py")
  add_test(NAME dynamo.strict-driver-cli
    COMMAND "${Python3_EXECUTABLE}" "${_dc_src}/tests/strict_driver_cli.py"
            "${_dc_src}/../driver/dynamo"
            "$<TARGET_FILE:dynamo-execute-project>"
            "${_dc_src}/../examples/14-strict-schedule")
  set_tests_properties(dynamo.strict-driver-cli PROPERTIES TIMEOUT 300)
endif()

# P1 items 4-5 — certificate bundles, offline replay, outcome classes.
if(EXISTS "${_dc_src}/src/bundle_tool.cpp")
  add_executable(dynamo-bundle src/bundle_tool.cpp)
  target_include_directories(dynamo-bundle PRIVATE "${_dc_src}/include")
  target_compile_features(dynamo-bundle PRIVATE cxx_std_20)
  if(EXISTS "${_dc_src}/tests/bundle_replay_test.cpp")
    add_executable(dynamo-bundle-replay-test tests/bundle_replay_test.cpp)
    target_include_directories(dynamo-bundle-replay-test PRIVATE "${_dc_src}/include")
    target_compile_features(dynamo-bundle-replay-test PRIVATE cxx_std_20)
    add_test(NAME dynamo.bundle-replay COMMAND dynamo-bundle-replay-test)
    set_tests_properties(dynamo.bundle-replay PROPERTIES TIMEOUT 60)
  endif()
  if(EXISTS "${_dc_src}/tests/bundle_cli.py")
    add_test(NAME dynamo.bundle-cli
             COMMAND "${Python3_EXECUTABLE}" "${_dc_src}/tests/bundle_cli.py"
                     "$<TARGET_FILE:dynamo-bundle>")
    set_tests_properties(dynamo.bundle-cli PROPERTIES TIMEOUT 120)
  endif()
endif()
