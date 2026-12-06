set(traceml_ccamr_dir "${CMAKE_CURRENT_LIST_DIR}/../ccamr")

add_library(traceml_ccamr STATIC "${traceml_ccamr_dir}/frontend.cpp" "${traceml_ccamr_dir}/ltrace.cpp")
target_compile_features(traceml_ccamr PUBLIC cxx_std_20)
target_link_libraries(traceml_ccamr PUBLIC traceml)
target_include_directories(traceml_ccamr PUBLIC "$<BUILD_INTERFACE:${traceml_ccamr_dir}>")
target_include_directories(traceml_ccamr SYSTEM PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}/../../../headstone/CCAMR/include")
libstone_warnings(traceml_ccamr)

if(LIMESTONE_BUILD_TOOLS)
  add_executable(traceml-ccamr "${traceml_ccamr_dir}/main.cpp")
  target_link_libraries(traceml-ccamr PRIVATE traceml_ccamr)
  libstone_warnings(traceml-ccamr)
endif()

if(LIMESTONE_BUILD_TESTS)
  add_executable(traceml-ccamr-test "${traceml_ccamr_dir}/test.cpp")
  target_link_libraries(traceml-ccamr-test PRIVATE traceml_ccamr)
  libstone_warnings(traceml-ccamr-test)
  add_test(NAME traceml-ccamr-library COMMAND traceml-ccamr-test
    "${traceml_ccamr_dir}/counter-vm.lua")
  if(TARGET traceml-ccamr)
    add_test(NAME traceml-ccamr-cli COMMAND traceml-ccamr
      "${traceml_ccamr_dir}/counter-vm.lua" dispatch --green program=2 --blue bias=0
      --red remaining=8 --red acc=0 --hot 1)
    set_tests_properties(traceml-ccamr-cli PROPERTIES PASS_REGULAR_EXPRESSION "result=42")
  endif()
endif()
