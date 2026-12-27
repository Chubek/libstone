cmake_minimum_required(VERSION 3.20)
project(EDIR VERSION 0.2.0 LANGUAGES C CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  include(CTest)
endif()
set(edir_tests_default "${BUILD_TESTING}")
set(edir_tools_default ON)
if(DEFINED NOVOSTONE_BUILD_TESTS)
  set(edir_tests_default "${NOVOSTONE_BUILD_TESTS}")
endif()
if(DEFINED NOVOSTONE_BUILD_TOOLS)
  set(edir_tools_default "${NOVOSTONE_BUILD_TOOLS}")
endif()
option(EDIR_BUILD_TESTS "Build EDIR regression tests" "${edir_tests_default}")
option(EDIR_BUILD_TOOLS "Build EDIR command-line tools" "${edir_tools_default}")
option(EDIR_BUILD_VERIFY "Build bounded Weighstone verification SDK" ON)
option(EDIR_BUILD_ADAPTERS "Build adapters for Sandstone architecture descriptions" ON)
if(EDIR_BUILD_TESTS)
  enable_testing()
endif()
get_filename_component(edir_repo "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
function(edir_warnings target)
  target_compile_options(${target} PRIVATE
    $<$<COMPILE_LANG_AND_ID:C,MSVC>:/W4>
    $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/W4>
    $<$<COMPILE_LANG_AND_ID:C,GNU,Clang,AppleClang>:-Wall;-Wextra;-Wpedantic>
    $<$<COMPILE_LANG_AND_ID:CXX,GNU,Clang,AppleClang>:-Wall;-Wextra;-Wpedantic>)
endfunction()
function(edir_test name source)
  add_executable(edir_test_${name} ${source})
  target_link_libraries(edir_test_${name} PRIVATE Novostone::EDIR)
  set_target_properties(edir_test_${name} PROPERTIES LINKER_LANGUAGE CXX)
  target_compile_options(edir_test_${name} PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-UNDEBUG>)
  add_test(NAME edir.${name} COMMAND edir_test_${name})
endfunction()
file(RELATIVE_PATH edir_bin_to_lib "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
function(edir_install_tool target)
  if(APPLE)
    set_target_properties(${target} PROPERTIES INSTALL_RPATH "@loader_path/${edir_bin_to_lib}")
  elseif(UNIX)
    set_target_properties(${target} PROPERTIES INSTALL_RPATH "$ORIGIN/${edir_bin_to_lib}")
  endif()
  install(TARGETS ${target} RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endfunction()

add_library(novostone_EDIR src/model.cpp src/codec.cpp src/serialization.cpp
  src/profile.cpp src/reference.cpp src/relocation.cpp src/stream.cpp src/c_api.cpp)
add_library(Novostone::EDIR ALIAS novostone_EDIR)
set_target_properties(novostone_EDIR PROPERTIES
  OUTPUT_NAME edir EXPORT_NAME EDIR VERSION "${PROJECT_VERSION}"
  SOVERSION "${PROJECT_VERSION_MAJOR}" POSITION_INDEPENDENT_CODE ON
  CXX_EXTENSIONS OFF WINDOWS_EXPORT_ALL_SYMBOLS ON)
if(APPLE)
  set_target_properties(novostone_EDIR PROPERTIES INSTALL_RPATH "@loader_path")
elseif(UNIX)
  set_target_properties(novostone_EDIR PROPERTIES INSTALL_RPATH "$ORIGIN")
endif()
target_compile_features(novostone_EDIR PUBLIC cxx_std_20)
target_include_directories(novostone_EDIR PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
find_path(EDIR_JSON_INCLUDE nlohmann/json.hpp HINTS
  "${edir_repo}/third_party/openaipp/third_party/nlohmann-json/single_include" REQUIRED)
target_include_directories(novostone_EDIR SYSTEM PRIVATE "${EDIR_JSON_INCLUDE}")
edir_warnings(novostone_EDIR)
install(TARGETS novostone_EDIR EXPORT EDIRTargets
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY include/edir DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")

if(EDIR_BUILD_VERIFY)
  add_library(novostone_EDIRVerify src/verify.cpp)
  add_library(Novostone::EDIRVerify ALIAS novostone_EDIRVerify)
  set_target_properties(novostone_EDIRVerify PROPERTIES OUTPUT_NAME edir_verify
    EXPORT_NAME EDIRVerify POSITION_INDEPENDENT_CODE ON CXX_EXTENSIONS OFF
    WINDOWS_EXPORT_ALL_SYMBOLS ON)
  if(APPLE)
    set_target_properties(novostone_EDIRVerify PROPERTIES INSTALL_RPATH "@loader_path")
  elseif(UNIX)
    set_target_properties(novostone_EDIRVerify PROPERTIES INSTALL_RPATH "$ORIGIN")
  endif()
  target_link_libraries(novostone_EDIRVerify PUBLIC Novostone::EDIR)
  target_include_directories(novostone_EDIRVerify SYSTEM PRIVATE
    "${edir_repo}/weighstone/include" "${edir_repo}/third_party/boost/include")
  edir_warnings(novostone_EDIRVerify)
  install(TARGETS novostone_EDIRVerify EXPORT EDIRTargets
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()
if(EDIR_BUILD_ADAPTERS)
  add_subdirectory(adapters)
endif()

if(EDIR_BUILD_TOOLS)
  add_executable(edir_cli tools/edir.cpp)
  target_link_libraries(edir_cli PRIVATE Novostone::EDIR)
  set_target_properties(edir_cli PROPERTIES OUTPUT_NAME edir)
  add_executable(edir_reference tools/edir_reference.cpp)
  target_link_libraries(edir_reference PRIVATE Novostone::EDIR)
  set_target_properties(edir_reference PROPERTIES OUTPUT_NAME edir-reference)
  edir_install_tool(edir_cli)
  edir_install_tool(edir_reference)
  if(EDIR_BUILD_VERIFY)
    add_executable(edir_verify_cli tools/edir_verify.cpp)
    target_link_libraries(edir_verify_cli PRIVATE Novostone::EDIRVerify)
    set_target_properties(edir_verify_cli PROPERTIES OUTPUT_NAME edir-verify)
    edir_install_tool(edir_verify_cli)
  endif()
endif()
if(EDIR_BUILD_TESTS)
  edir_test(model tests/model.cpp)
  edir_test(codec tests/codec.cpp)
  edir_test(relocation tests/relocation.cpp)
  edir_test(stream tests/stream.cpp)
  edir_test(fuzz_smoke tests/fuzz_smoke.cpp)
  edir_test(serialization tests/serialization.cpp)
  edir_test(reference tests/reference.cpp)
  target_compile_definitions(edir_test_reference PRIVATE
    EDIR_REFERENCE_PROFILE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/profiles")
  edir_test(c_api tests/c_api.c)
  target_compile_features(edir_test_c_api PRIVATE c_std_11)
  if(EDIR_BUILD_VERIFY)
    edir_test(verify tests/verify.cpp)
    target_link_libraries(edir_test_verify PRIVATE Novostone::EDIRVerify)
    if(EDIR_BUILD_TOOLS)
      add_test(NAME edir.verify-cli COMMAND edir_verify_cli
        "${CMAKE_CURRENT_SOURCE_DIR}/profiles/rv64-mini.edir.json" --form rv64.c.nop)
    endif()
  endif()
  if(EDIR_BUILD_TOOLS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    find_program(EDIR_GNU_AS as)
    find_program(EDIR_GNU_OBJCOPY objcopy)
    if(EDIR_GNU_AS AND EDIR_GNU_OBJCOPY AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
      add_test(NAME edir.gnu-x86-goldens COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/gnu_x86.py" "${EDIR_GNU_AS}" "${EDIR_GNU_OBJCOPY}")
    endif()
    add_test(NAME edir.cli COMMAND Python3::Interpreter
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli.py" $<TARGET_FILE:edir_cli>)
  endif()
endif()
install(DIRECTORY profiles/ DESTINATION "${CMAKE_INSTALL_DATADIR}/edir/profiles")
install(DIRECTORY docs/ DESTINATION "${CMAKE_INSTALL_DATADIR}/edir/docs")
install(DIRECTORY examples/ DESTINATION "${CMAKE_INSTALL_DATADIR}/edir/examples")
install(FILES README.md DESTINATION "${CMAKE_INSTALL_DATADIR}/edir")
set(edir_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/EDIR")
configure_package_config_file(cmake/EDIRConfig.cmake.in EDIRConfig.cmake
  INSTALL_DESTINATION "${edir_package_dir}")
write_basic_package_version_file(EDIRConfigVersion.cmake
  VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMajorVersion)
install(EXPORT EDIRTargets NAMESPACE Novostone:: DESTINATION "${edir_package_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/EDIRConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/EDIRConfigVersion.cmake" DESTINATION "${edir_package_dir}")
