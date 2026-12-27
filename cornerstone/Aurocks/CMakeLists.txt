cmake_minimum_required(VERSION 3.20)
project(Aurocks LANGUAGES C CXX)

get_filename_component(AUROCKS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
include("${AUROCKS_ROOT}/cmake/LibstoneBuild.cmake")
set(vendor "${LIBSTONE_THIRD_PARTY_DIR}")

if(NOT TARGET chomsky3)
  set(BUILD_SHARED_LIBS OFF)
  set(CHOMSKY3_ENABLE_JIT OFF)
  set(CHOMSKY3_INSTALL OFF)
  set(CHOMSKY3_BUILD_REGEXPPC OFF)
  set(chomsky_source "${vendor}/libchomsky3")
  if(NOT EXISTS "${chomsky_source}/CMakeLists.txt")
    set(chomsky_source "${AUROCKS_ROOT}/leadstone/LibChomsky3")
  endif()
  add_subdirectory("${chomsky_source}" vendor/chomsky3 EXCLUDE_FROM_ALL)
endif()
if(NOT TARGET libglr)
  set(BUILD_TESTS OFF)
  set(BUILD_EXAMPLES OFF)
  set(BUILD_DOCUMENTATION OFF)
  set(EMBED_MD_DOCS OFF)
  set(BUILD_DISAMBSTD OFF)
  set(BUILD_REWRITELIB OFF)
  set(BUILD_MOOSEDOG OFF)
  set(ENABLE_CACHE OFF)
  set(INSTALL_GLRpp OFF)
  set(GLR_KLIB_DIR "${vendor}/klib")
  set(GLR_CTL_DIR "${vendor}/ctl")
  set(glr_source "${vendor}/libglr")
  if(NOT EXISTS "${glr_source}/CMakeLists.txt")
    set(glr_source "${AUROCKS_ROOT}/leadstone/LibGLR")
  endif()
  add_subdirectory("${glr_source}" vendor/glr EXCLUDE_FROM_ALL)
endif()

# No interpreter executable, native loader, I/O, OS or debug library.
set(lua_sources lapi lauxlib lbaselib lcode lctype ldebug ldo ldump lfunc lgc
    llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio)
list(TRANSFORM lua_sources PREPEND "${vendor}/lua/")
list(TRANSFORM lua_sources APPEND ".c")
add_library(aurocks_lua STATIC ${lua_sources})
target_include_directories(aurocks_lua PUBLIC "${vendor}/lua")
target_compile_features(aurocks_lua PRIVATE c_std_99)
target_link_libraries(aurocks_lua PUBLIC m)
set_target_properties(aurocks_lua PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(aurocks_compiler STATIC
  src/Compiler.cpp src/Frontend.cpp src/Backend.cpp src/Emitter.cpp
  src/LinkedEmitter.cpp src/Extensions.cpp src/Retarget.cpp SDK/Extensions.cpp)
add_library(Aurocks::Compiler ALIAS aurocks_compiler)
add_library(Aurocks::SDK ALIAS aurocks_compiler)
target_compile_features(aurocks_compiler PUBLIC cxx_std_20)
target_include_directories(aurocks_compiler PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_include_directories(aurocks_compiler SYSTEM PRIVATE
  "${AUROCKS_ROOT}" "${AUROCKS_ROOT}/firestone/liblr")
target_link_libraries(aurocks_compiler PRIVATE libglr chomsky3 aurocks_lua)
libstone_warnings(aurocks_compiler)

add_library(aurocks_runtime STATIC src/Runtime.c)
add_library(Aurocks::Runtime ALIAS aurocks_runtime)
target_compile_features(aurocks_runtime PUBLIC c_std_99 PRIVATE c_std_11)
target_include_directories(aurocks_runtime PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(aurocks_runtime PUBLIC libglr)
libstone_warnings(aurocks_runtime)

add_library(aurocks_fault_runtime STATIC src/FaultRuntime.cpp)
add_library(Aurocks::FaultRuntime ALIAS aurocks_fault_runtime)
target_compile_features(aurocks_fault_runtime PRIVATE cxx_std_20)
target_include_directories(aurocks_fault_runtime PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_include_directories(aurocks_fault_runtime SYSTEM PRIVATE "${AUROCKS_ROOT}/firestone/liblr")
libstone_warnings(aurocks_fault_runtime)

if(LIBSTONE_BUILD_TOOLS)
  add_executable(aurocks CLI/main.cpp CLI/Profiles.cpp)
  target_compile_definitions(aurocks PRIVATE
    AUROCKS_PROFILE_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/profiles")
  target_link_libraries(aurocks PRIVATE aurocks_compiler)
  libstone_warnings(aurocks)

  add_executable(laurocks-ccamr lua/run.cpp)
  target_compile_features(laurocks-ccamr PRIVATE cxx_std_17)
  target_include_directories(laurocks-ccamr SYSTEM PRIVATE "${AUROCKS_ROOT}/headstone/CCAMR/include")
  libstone_warnings(laurocks-ccamr)
endif()

if(LIBSTONE_BUILD_TESTS)
  enable_testing()
  add_executable(aurocks_sdk_example SDK/example.cpp)
  target_link_libraries(aurocks_sdk_example PRIVATE Aurocks::SDK)
  libstone_warnings(aurocks_sdk_example)
  add_test(NAME aurocks.sdk COMMAND aurocks_sdk_example)
  add_executable(aurocks_c_api_test tests/c_api.c)
  target_link_libraries(aurocks_c_api_test PRIVATE aurocks_compiler)
  add_test(NAME aurocks.c_api COMMAND aurocks_c_api_test)
  add_executable(aurocks_linked_test tests/linked.c)
  target_link_libraries(aurocks_linked_test PRIVATE aurocks_runtime)
  add_test(NAME aurocks.linked COMMAND aurocks_linked_test)
  if(TARGET aurocks)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME aurocks.integration COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration.py" "$<TARGET_FILE:aurocks>"
      "${CMAKE_C_COMPILER}")
    add_test(NAME aurocks.ccamr_lua COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/examples/ccamr/test.py" "$<TARGET_FILE:laurocks-ccamr>"
      "$<TARGET_FILE:aurocks>" "${CMAKE_C_COMPILER}")
    if(UNIX)
      find_program(AUROCKS_M4 NAMES m4)
      if(AUROCKS_M4)
        execute_process(COMMAND "${AUROCKS_M4}" --version OUTPUT_VARIABLE m4_version
                        ERROR_QUIET)
        if(m4_version MATCHES "GNU M4")
          add_test(NAME aurocks.retarget COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/retarget.py" "$<TARGET_FILE:aurocks>"
            "${AUROCKS_M4}" "${CMAKE_CURRENT_SOURCE_DIR}/profiles"
            "${CMAKE_C_COMPILER}" "${CMAKE_CXX_COMPILER}")
        endif()
      endif()
    endif()
    set(fault_parsers)
    foreach(backend portable liblr libglr)
      set(fault_case "${CMAKE_CURRENT_BINARY_DIR}/faults_${backend}.c")
      set(fault_target "aurocks_faults_${backend}")
      add_custom_command(OUTPUT "${fault_case}"
        COMMAND aurocks --backend "${backend}" -o "${fault_case}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/faults.g"
        DEPENDS aurocks tests/faults.g
        VERBATIM)
      add_executable(${fault_target} "${fault_case}")
      target_link_libraries(${fault_target} PRIVATE aurocks_fault_runtime)
      set_target_properties(${fault_target} PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
      if(backend STREQUAL "libglr")
        target_compile_definitions(${fault_target} PRIVATE TEST_LINKED)
        target_link_libraries(${fault_target} PRIVATE aurocks_runtime)
        set_target_properties(${fault_target} PROPERTIES C_STANDARD 11)
      endif()
      libstone_warnings(${fault_target})
      list(APPEND fault_parsers "$<TARGET_FILE:${fault_target}>")
    endforeach()
    add_test(NAME aurocks.faults COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/faults.py" "$<TARGET_FILE:aurocks>" ${fault_parsers})
    set(linked_case "${CMAKE_CURRENT_BINARY_DIR}/linked_generated.c")
    add_custom_command(OUTPUT "${linked_case}"
      COMMAND aurocks --backend libglr --entrypoint parse_linked
              -o "${linked_case}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/linked.g"
      DEPENDS aurocks tests/linked.g
      VERBATIM)
    add_executable(aurocks_linked_generated_test "${linked_case}")
    target_link_libraries(aurocks_linked_generated_test PRIVATE aurocks_runtime)
    set_target_properties(aurocks_linked_generated_test PROPERTIES
      C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    libstone_warnings(aurocks_linked_generated_test)
    add_test(NAME aurocks.linked_generated COMMAND aurocks_linked_generated_test)
  endif()
endif()
