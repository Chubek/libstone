add_executable(test_basic test_basic.c)
target_link_libraries(test_basic PRIVATE xtl)
add_test(NAME basic COMMAND test_basic)

add_test(NAME list_string_dict COMMAND xtlsh
    ${CMAKE_CURRENT_SOURCE_DIR}/commands/list_string_dict.tcl)

if(XTL_USE_TTYPACK)
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME xtlsh_tty COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/xtlsh_tty.py $<TARGET_FILE:xtlsh>)
    set_tests_properties(xtlsh_tty PROPERTIES TIMEOUT 45)
  endif()
endif()

add_executable(test_il test_il.c)
target_link_libraries(test_il PRIVATE xtl)
target_include_directories(test_il PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_test(NAME il COMMAND test_il)

add_executable(test_trace_jit test_trace_jit.c)
target_link_libraries(test_trace_jit PRIVATE xtl)
target_include_directories(test_trace_jit PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_test(NAME trace_jit COMMAND test_trace_jit)

add_executable(test_parser test_parser.c)
target_link_libraries(test_parser PRIVATE xtl)
target_include_directories(test_parser PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_test(NAME parser COMMAND test_parser)

add_executable(test_tcl_util test_tcl_util.c)
target_link_libraries(test_tcl_util PRIVATE xtl)
add_test(NAME tcl_util COMMAND test_tcl_util)

add_executable(test_tcl_package_event test_tcl_package_event.c)
target_link_libraries(test_tcl_package_event PRIVATE xtl)
add_test(NAME tcl_package_event COMMAND test_tcl_package_event)

add_executable(test_differential test_differential.c)
target_link_libraries(test_differential PRIVATE xtl)
find_program(XTL_TEST_TCLSH NAMES tclsh9.1 tclsh9.0 tclsh
    HINTS "$ENV{HOME}/tcl/unix" NAMES_PER_DIR)
if(XTL_TEST_TCLSH)
  target_compile_definitions(test_differential PRIVATE XTL_TEST_TCLSH="${XTL_TEST_TCLSH}")
endif()
add_test(NAME differential COMMAND test_differential)
set_tests_properties(differential PROPERTIES SKIP_RETURN_CODE 77)

if(XTL_USE_MEMTKX)
  add_executable(test_xtlmt test_xtlmt.c)
  target_link_libraries(test_xtlmt PRIVATE xtl)
  target_compile_definitions(test_xtlmt PRIVATE XTL_HAS_MEMTKX)
  target_include_directories(test_xtlmt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
  add_test(NAME xtlmt COMMAND test_xtlmt)
endif()

add_library(testffi SHARED ffi_sample.c)
set_target_properties(testffi PROPERTIES
    PREFIX ""
    OUTPUT_NAME "testffi"
)

add_executable(test_ffi test_ffi.c)
target_link_libraries(test_ffi PRIVATE xtl)
add_dependencies(test_ffi testffi)
add_test(NAME ffi COMMAND test_ffi $<TARGET_FILE:testffi>)

add_library(compatsample SHARED compat_sample.c)
target_include_directories(compatsample PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../include)
set_target_properties(compatsample PROPERTIES
    PREFIX ""
    OUTPUT_NAME "compat_sample"
)

add_executable(test_compat test_compat.c)
target_link_libraries(test_compat PRIVATE xtl ${CMAKE_DL_LIBS})
# Extension .so resolves Tcl_* against this executable.
set_target_properties(test_compat PROPERTIES ENABLE_EXPORTS ON)
add_dependencies(test_compat compatsample)
add_test(NAME compat COMMAND test_compat $<TARGET_FILE:compatsample>)

add_executable(test_tcl_values test_tcl_values.c)
target_link_libraries(test_tcl_values PRIVATE xtl)
add_test(NAME tcl_values COMMAND test_tcl_values)

# Extra cc flags for the transpile round trip (sanitizers must match the
# libraries when this tree itself is built with them).
set(_tcl2c_cc_flags "")
if(CMAKE_C_FLAGS MATCHES "sanitize=address")
  set(_tcl2c_cc_flags "-fsanitize=address,undefined")
endif()
if(_tcl2c_cc_flags)
  add_test(NAME transpile
      COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/transpile_check.sh
          $<TARGET_FILE:tcl2c>
          ${CMAKE_CURRENT_SOURCE_DIR}/../include
          $<TARGET_FILE:xtl>
          ${_tcl2c_cc_flags})
else()
  add_test(NAME transpile
      COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/transpile_check.sh
          $<TARGET_FILE:tcl2c>
          ${CMAKE_CURRENT_SOURCE_DIR}/../include
          $<TARGET_FILE:xtl>)
endif()
