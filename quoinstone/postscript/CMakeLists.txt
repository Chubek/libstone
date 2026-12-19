cmake_minimum_required(VERSION 3.20)
project(Postscript VERSION 0.1.0 LANGUAGES CXX)

option(POSTSCRIPT_BUILD_CLI "Build the PostScript stack driver" ON)
option(POSTSCRIPT_BUILD_REPL "Build the TTyPack interactive PostScript REPL" "${UNIX}")
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
set(ccamr_include "${CMAKE_CURRENT_SOURCE_DIR}/../../headstone/CCAMR/include")

# Bundle trusted modules at configure time. Installed binaries need no script path.
set(bundle "${CMAKE_CURRENT_BINARY_DIR}/modules.inc")
file(GLOB commands CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Commands/*.lua")
set(runtime "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/vm.lua")
set(scanner "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/scanner.lua")
set(execution "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/execution.lua")
set(session_driver "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/session_driver.lua")
set(numeric "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/numeric.lua")
set(graphics "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/graphics.lua")
set(output "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/output.lua")
set(font_resources "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/font_resources.lua")
set(streams "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/streams.lua")
set(save_restore "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/save_restore.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${commands}
  "${runtime}" "${scanner}" "${execution}" "${session_driver}" "${numeric}"
  "${graphics}" "${output}" "${font_resources}" "${streams}" "${save_restore}")
file(READ "${runtime}" vm)
file(READ "${scanner}" scanner_code)
file(READ "${execution}" execution_code)
file(READ "${session_driver}" session_driver_code)
file(READ "${numeric}" numeric_code)
file(READ "${graphics}" graphics_code)
file(READ "${output}" output_code)
file(READ "${font_resources}" font_resources_code)
file(READ "${streams}" streams_code)
file(READ "${save_restore}" save_restore_code)
set(data "static constexpr const char* runtime = R\"PSVM(${vm})PSVM\";\n")
string(APPEND data "static constexpr const char* scanner = R\"PSSCAN(${scanner_code})PSSCAN\";\n")
string(APPEND data "static constexpr const char* execution = R\"PSEXEC(${execution_code})PSEXEC\";\n")
string(APPEND data "static constexpr const char* session_driver = R\"PSSESSION(${session_driver_code})PSSESSION\";\n")
string(APPEND data "static constexpr const char* numeric = R\"PSNUM(${numeric_code})PSNUM\";\n")
string(APPEND data "static constexpr const char* graphics = R\"PSGRAPH(${graphics_code})PSGRAPH\";\n")
string(APPEND data "static constexpr const char* output = R\"PSOUTPUT(${output_code})PSOUTPUT\";\n")
string(APPEND data "static constexpr const char* font_resources = R\"PSFONT(${font_resources_code})PSFONT\";\n")
string(APPEND data "static constexpr const char* streams = R\"PSSTREAM(${streams_code})PSSTREAM\";\n")
string(APPEND data "static constexpr const char* save_restore = R\"PSSAVE(${save_restore_code})PSSAVE\";\n")
string(APPEND data "static constexpr const char* modules[] = {\n")
foreach(path IN LISTS commands)
  file(READ "${path}" code)
  string(APPEND data "R\"PSCMD(${code})PSCMD\",\n")
endforeach()
string(APPEND data "};\n")
file(CONFIGURE OUTPUT "${bundle}" CONTENT "${data}" @ONLY)

add_library(quoinstone_postscript STATIC
  src/device.cpp src/interpreter.cpp src/operator.cpp src/output.cpp src/session.cpp)
add_library(Quoinstone::Postscript ALIAS quoinstone_postscript)
set_target_properties(quoinstone_postscript PROPERTIES EXPORT_NAME Postscript)
target_compile_features(quoinstone_postscript PUBLIC cxx_std_17)
target_include_directories(quoinstone_postscript PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
  PRIVATE "${ccamr_include}" "${CMAKE_CURRENT_BINARY_DIR}")
if(POSTSCRIPT_BUILD_CLI)
  add_executable(quoin-ps tools/main.cpp)
  target_link_libraries(quoin-ps PRIVATE Quoinstone::Postscript)
  install(TARGETS quoin-ps RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  include(CTest)
endif()
if(BUILD_TESTING)
  add_executable(postscript_execution_api tests/execution-api.cpp)
  target_link_libraries(postscript_execution_api PRIVATE Quoinstone::Postscript)
  add_test(NAME postscript.execution_api COMMAND postscript_execution_api)
  foreach(test IN ITEMS session-api device-api save-restore stdout-api)
    add_executable(postscript_${test} tests/${test}.cpp)
    target_link_libraries(postscript_${test} PRIVATE Quoinstone::Postscript)
    add_test(NAME postscript.${test} COMMAND postscript_${test})
  endforeach()
  add_executable(postscript_operator_sdk tests/operator-sdk.cpp)
  target_link_libraries(postscript_operator_sdk PRIVATE Quoinstone::Postscript)
  add_test(NAME postscript.operator_sdk COMMAND postscript_operator_sdk ${commands})
  add_executable(postscript_output_api tests/output-api.cpp)
  target_link_libraries(postscript_output_api PRIVATE Quoinstone::Postscript)
  target_include_directories(postscript_output_api PRIVATE "${ccamr_include}")
  add_test(NAME postscript.output_api COMMAND postscript_output_api "${CMAKE_CURRENT_SOURCE_DIR}")
  add_executable(postscript_page_collector tests/page-collector.cpp)
  target_link_libraries(postscript_page_collector PRIVATE Quoinstone::Postscript)
  add_test(NAME postscript.page_collector COMMAND postscript_page_collector)
  add_executable(postscript_mock_bookbinder examples/mock-bookbinder.cpp)
  target_link_libraries(postscript_mock_bookbinder PRIVATE Quoinstone::Postscript)
  add_test(NAME postscript.mock_bookbinder COMMAND postscript_mock_bookbinder)
  set_tests_properties(postscript.mock_bookbinder PROPERTIES
    PASS_REGULAR_EXPRESSION "2 booklets, 2 sheets each")
  if(POSTSCRIPT_BUILD_CLI)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
      foreach(test IN ITEMS execution-driver access-driver binary-sequences filter-driver
                            stdout-driver resource-driver)
        string(REPLACE "-" "_" test_name "${test}")
        add_test(NAME postscript.${test_name}
          COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/${test}.py"
                  "$<TARGET_FILE:quoin-ps>")
      endforeach()
      add_test(NAME postscript.path_operators
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/path-operators.py"
                "$<TARGET_FILE:quoin-ps>" --driver-only)
    endif()
  endif()
endif()

if(POSTSCRIPT_BUILD_REPL)
  add_subdirectory(repl)
  set_target_properties(quoinstone_postscript_repl PROPERTIES EXPORT_NAME PostscriptRepl)
  install(TARGETS quoinstone_postscript_repl EXPORT QuoinstonePostscriptTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
  install(TARGETS quoin-ps-repl RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()

set(postscript_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/QuoinstonePostscript")
configure_package_config_file(cmake/QuoinstonePostscriptConfig.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/QuoinstonePostscriptConfig.cmake"
  INSTALL_DESTINATION "${postscript_package_dir}")
write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/QuoinstonePostscriptConfigVersion.cmake"
  VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMajorVersion)
install(TARGETS quoinstone_postscript EXPORT QuoinstonePostscriptTargets
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(EXPORT QuoinstonePostscriptTargets
  NAMESPACE Quoinstone:: DESTINATION "${postscript_package_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/QuoinstonePostscriptConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/QuoinstonePostscriptConfigVersion.cmake"
  DESTINATION "${postscript_package_dir}")
