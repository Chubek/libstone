if(NOT TARGET traceml_ccamr OR NOT CMAKE_POSITION_INDEPENDENT_CODE)
  message(FATAL_ERROR "The CCAMR SDK plugin needs Limestone with the CCAMR frontend and -DCMAKE_POSITION_INDEPENDENT_CODE=ON")
endif()
add_library(traceml_sdk_ccamr MODULE ccamr_machine.cpp)
target_compile_features(traceml_sdk_ccamr PRIVATE cxx_std_20)
target_link_libraries(traceml_sdk_ccamr PRIVATE traceml_sdk_plugin traceml_ccamr)
set_target_properties(traceml_sdk_ccamr PROPERTIES
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES
  PREFIX "" OUTPUT_NAME "traceml-ccamr-machine")
libstone_warnings(traceml_sdk_ccamr)
if(TRACEML_SDK_BUILD_TESTS)
  add_test(NAME traceml-sdk-ccamr-machine
    COMMAND "${CMAKE_COMMAND}"
      "-DCLI=$<TARGET_FILE:traceml-sdk>" "-DPLUGIN=$<TARGET_FILE:traceml_sdk_ccamr>"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}"
      "-DEXAMPLE=${CMAKE_CURRENT_SOURCE_DIR}/../../../ccamr/counter-vm.lua"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/test.cmake")
endif()
