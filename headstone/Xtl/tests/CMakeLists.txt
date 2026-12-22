# C tests use assert for both checks and calls under test. Keep those
# operations enabled even when the library is built in Release mode.
if(MSVC)
  add_compile_options(/UNDEBUG)
else()
  add_compile_options(-UNDEBUG)
endif()

add_executable(test_basic test_basic.c)
target_link_libraries(test_basic PRIVATE xtl)
add_test(NAME basic COMMAND test_basic)

add_executable(test_dsl test_dsl.c)
target_link_libraries(test_dsl PRIVATE xtl)
add_test(NAME dsl_dialect COMMAND test_dsl "${CMAKE_CURRENT_BINARY_DIR}/dsl-input.tmp")

add_subdirectory(phase3)

add_test(NAME list_string_dict COMMAND xtlsh
    ${CMAKE_CURRENT_SOURCE_DIR}/commands/list_string_dict.tcl)
add_test(NAME info_proc COMMAND xtlsh
    ${CMAKE_CURRENT_SOURCE_DIR}/commands/info_proc.tcl)
add_test(NAME binary_commands COMMAND xtlsh
    ${CMAKE_CURRENT_SOURCE_DIR}/commands/binary.tcl)
add_test(NAME regexp_commands COMMAND xtlsh
    ${CMAKE_CURRENT_SOURCE_DIR}/commands/regexp.tcl)
add_test(NAME dict_extended COMMAND xtlsh
    ${CMAKE_CURRENT_SOURCE_DIR}/commands/dict_extended.tcl)
add_test(NAME list_extended COMMAND xtlsh
    ${CMAKE_CURRENT_SOURCE_DIR}/commands/list_extended.tcl)
add_test(NAME string_extended COMMAND xtlsh
    ${CMAKE_CURRENT_SOURCE_DIR}/commands/string_extended.tcl)
add_test(NAME format_scan COMMAND xtlsh
    ${CMAKE_CURRENT_SOURCE_DIR}/commands/format_scan.tcl)

add_executable(test_async_api test_async_api.c)
target_link_libraries(test_async_api PRIVATE xtl)
add_test(NAME async_api COMMAND test_async_api)

add_executable(test_zlib_api test_zlib_api.c)
target_link_libraries(test_zlib_api PRIVATE xtl)
add_test(NAME zlib_api COMMAND test_zlib_api)

add_executable(test_parse_api test_parse_api.c)
target_link_libraries(test_parse_api PRIVATE xtl)
add_test(NAME parse_api COMMAND test_parse_api)

if(UNIX)
  add_test(NAME package_discovery COMMAND xtlsh
      ${CMAKE_CURRENT_SOURCE_DIR}/commands/package_discovery.tcl
      ${CMAKE_CURRENT_SOURCE_DIR}/package-fixtures)
  add_test(NAME package_discovery_env COMMAND xtlsh
      ${CMAKE_CURRENT_SOURCE_DIR}/commands/package_discovery_env.tcl)
  set_tests_properties(package_discovery_env PROPERTIES ENVIRONMENT
      "TCLLIBPATH=${CMAKE_CURRENT_SOURCE_DIR}/package-fixtures/extra")
  add_executable(test_unicode_api test_unicode_api.c)
  target_link_libraries(test_unicode_api PRIVATE xtl)
  add_test(NAME unicode_api COMMAND test_unicode_api)
  add_executable(test_encoding_api test_encoding_api.c)
  target_link_libraries(test_encoding_api PRIVATE xtl)
  add_test(NAME encoding_api COMMAND test_encoding_api)
  add_test(NAME filesystem_commands COMMAND xtlsh
      ${CMAKE_CURRENT_SOURCE_DIR}/commands/filesystem.tcl)
  add_test(NAME channel_commands COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/run_channels.sh
      $<TARGET_FILE:xtlsh> ${CMAKE_CURRENT_SOURCE_DIR}/commands/channels.tcl)
  add_executable(test_thread_api test_thread_api.c)
  target_link_libraries(test_thread_api PRIVATE xtl Threads::Threads)
  add_test(NAME thread_api COMMAND test_thread_api)
  add_executable(test_filehandler test_filehandler.c)
  target_link_libraries(test_filehandler PRIVATE xtl)
  add_test(NAME filehandler COMMAND test_filehandler)
  add_executable(test_environment_api test_environment_api.c)
  target_link_libraries(test_environment_api PRIVATE xtl)
  add_test(NAME environment_api COMMAND test_environment_api)
  add_executable(test_channels_api test_channels_api.c)
  target_link_libraries(test_channels_api PRIVATE xtl)
  add_test(NAME channels_api COMMAND test_channels_api)
add_executable(test_channel_interop test_channel_interop.c)
  target_link_libraries(test_channel_interop PRIVATE xtl)
  add_test(NAME channel_interop COMMAND test_channel_interop)
  add_executable(test_channel_ir test_channel_ir.c)
  target_include_directories(test_channel_ir PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
  target_link_libraries(test_channel_ir PRIVATE xtl)
  add_test(NAME channel_ir COMMAND test_channel_ir)
endif()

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
if(XTL_NATIVE_JIT AND XTL_USE_DYNAMO)
    target_compile_definitions(test_trace_jit PRIVATE XTL_TEST_DYNAMO=1)
endif()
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
find_program(XTL_TEST_TCLSH NAMES tclsh9.1 tclsh9.0
    HINTS "$ENV{HOME}/tcl/unix" NAMES_PER_DIR)
if(XTL_TEST_TCLSH)
  target_compile_definitions(test_differential PRIVATE XTL_TEST_TCLSH="${XTL_TEST_TCLSH}")
endif()
add_test(NAME differential COMMAND test_differential)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../../quoinstone/latex/extensions/xtl_script_sources_test.cpp")
  add_executable(test_quoinlatex_xtl
    ../../../quoinstone/latex/extensions/xtl_script_sources_test.cpp
    ../../../quoinstone/core/expander.cpp)
  target_link_libraries(test_quoinlatex_xtl PRIVATE xtl)
  set_target_properties(test_quoinlatex_xtl PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
  add_test(NAME quoinlatex_xtl COMMAND test_quoinlatex_xtl)
endif()
set_tests_properties(differential PROPERTIES SKIP_RETURN_CODE 77)

if(XTL_USE_MEMTKX)
  add_executable(test_xtlmt test_xtlmt.c)
  target_link_libraries(test_xtlmt PRIVATE xtl)
  target_compile_definitions(test_xtlmt PRIVATE XTL_HAS_MEMTKX)
  target_include_directories(test_xtlmt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
  add_test(NAME xtlmt COMMAND test_xtlmt)
endif()

if(XTL_USE_FFI)
  add_library(testffi SHARED ffi_sample.c)
  set_target_properties(testffi PROPERTIES
      PREFIX ""
      OUTPUT_NAME "testffi"
  )

  add_executable(test_ffi test_ffi.c)
  target_link_libraries(test_ffi PRIVATE xtl)
  add_dependencies(test_ffi testffi)
  add_test(NAME ffi COMMAND test_ffi $<TARGET_FILE:testffi>)

  add_library(test_ffi_loader_fixture SHARED ffi_loader_fixture.c)
  add_executable(test_ffi_loader test_ffi_loader.cpp)
  target_link_libraries(test_ffi_loader PRIVATE xtl)
  add_test(NAME ffi_loader COMMAND test_ffi_loader $<TARGET_FILE_NAME:test_ffi_loader_fixture>
      WORKING_DIRECTORY $<TARGET_FILE_DIR:test_ffi_loader_fixture>)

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
endif()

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

add_test(NAME protocol COMMAND xtlsh ${CMAKE_CURRENT_SOURCE_DIR}/commands/protocol.tcl)

# Phase 4: native stack switching, hot procedure compilation, package tooling.
add_test(NAME phase4_runtime COMMAND xtlsh
    ${CMAKE_CURRENT_SOURCE_DIR}/phase4/runtime.tcl
    ${CMAKE_CURRENT_SOURCE_DIR}/../library/oo-subset.tcl)
add_executable(test_coro_lifecycle phase4/coro_lifecycle.c)
target_link_libraries(test_coro_lifecycle PRIVATE xtl)
add_test(NAME phase4_coro_lifecycle COMMAND test_coro_lifecycle)
if(UNIX AND NOT APPLE)
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME phase4_tooling COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/phase4/tooling.py
      ${CMAKE_CURRENT_SOURCE_DIR}/.. $<TARGET_FILE:xtlsh>
      $<TARGET_FILE:xtl-aot> $<TARGET_FILE:xtl> ${CMAKE_C_COMPILER} ${XTL_USE_FFI})
  endif()
endif()
