# headers only — no ldynamo, no PkgConfig::JsonCpp, no Headstone::CCAMR.
# Header-only: host/include/dynamo/bundle.hpp depends on semantic.hpp,
# certificate.hpp, payload_verification.hpp and pipeline.hpp only.
#
# targets: dynamo-bundle (tool), bundle_replay_test (header-only test)
#
# INTEGRATOR: this file registers the test target itself. If you instead add the
# stem `bundle_replay_test` to DYNAMO_AGENT_TESTS in host/cmake/dynamo_agents.cmake
# (it follows that convention), DELETE the `bundle_replay_test` block below —
# registering both would create a duplicate CTest name. The `if(NOT TARGET)`
# guard only protects the CMake target, not the test name.

if(NOT TARGET dynamo-bundle)
  add_executable(dynamo-bundle src/bundle_tool.cpp)
  target_include_directories(dynamo-bundle PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_compile_features(dynamo-bundle PRIVATE cxx_std_20)
endif()

if(BUILD_TESTING)
  if(NOT TARGET bundle_replay_test)
    add_executable(bundle_replay_test tests/bundle_replay_test.cpp)
    target_include_directories(bundle_replay_test PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_features(bundle_replay_test PRIVATE cxx_std_20)
    add_test(NAME dynamo.bundle-replay COMMAND bundle_replay_test)
    set_tests_properties(dynamo.bundle-replay PROPERTIES TIMEOUT 60)
  endif()

  if(TARGET dynamo-bundle AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/bundle_cli.py")
    add_test(NAME dynamo.bundle-cli
             COMMAND "${Python3_EXECUTABLE}"
                     "${CMAKE_CURRENT_SOURCE_DIR}/tests/bundle_cli.py"
                     "$<TARGET_FILE:dynamo-bundle>")
    set_tests_properties(dynamo.bundle-cli PROPERTIES TIMEOUT 120)
  endif()
endif()
