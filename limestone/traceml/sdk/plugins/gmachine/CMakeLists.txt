add_library(traceml_gmachine MODULE gmachine.cpp)
target_compile_features(traceml_gmachine PRIVATE cxx_std_20)
target_link_libraries(traceml_gmachine PRIVATE traceml_sdk_plugin)
target_include_directories(traceml_gmachine PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../../../../.." "${CMAKE_CURRENT_LIST_DIR}/../../..")
set_target_properties(traceml_gmachine PROPERTIES
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES
  PREFIX "" OUTPUT_NAME "traceml-gmachine")
libstone_warnings(traceml_gmachine)
if(TRACEML_SDK_BUILD_TESTS)
  add_test(NAME traceml-sdk-gmachine
    COMMAND "${CMAKE_COMMAND}"
      "-DCLI=$<TARGET_FILE:traceml-sdk>" "-DPLUGIN=$<TARGET_FILE:traceml_gmachine>"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}"
      "-DEXAMPLE=${CMAKE_CURRENT_SOURCE_DIR}/example.gm" -P "${CMAKE_CURRENT_SOURCE_DIR}/test.cmake")
endif()
