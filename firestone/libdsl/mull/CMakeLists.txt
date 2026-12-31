cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(MuLL VERSION 1.2.0 LANGUAGES CXX)
  include(GNUInstallDirs)
  include(CTest)
  set(FIRESTONE_BUILD_TESTS "${BUILD_TESTING}")
endif()

add_subdirectory(capi)
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
set(mull_bin "${CMAKE_CURRENT_BINARY_DIR}/bin")
set(mull_libexec "${CMAKE_INSTALL_LIBEXECDIR}/mull")
set(mull_share "${CMAKE_INSTALL_DATADIR}/firestone/mull")
set(mull_lib "${CMAKE_INSTALL_LIBDIR}/firestone")
set(mull_rules "${CMAKE_CURRENT_SOURCE_DIR}/../rwbank")
set(mull_isa "${CMAKE_CURRENT_SOURCE_DIR}/../instr")

file(RELATIVE_PATH MULL_DRIVER_FROM_BIN "${CMAKE_INSTALL_FULL_BINDIR}"
  "${CMAKE_INSTALL_FULL_LIBEXECDIR}/mull/mull.py")
configure_file(bin/MuLL "${mull_bin}/MuLL" @ONLY)
configure_file(cli/mull.py "${mull_bin}/mull.py" COPYONLY)

add_executable(mull-cpp cli/worker.cpp)
if(MULL_WITH_TILLY)
  if(NOT TARGET Tourchstone::extens1bl)
    find_package(Extens1bl CONFIG REQUIRED)
  endif()
  target_link_libraries(mull-cpp PRIVATE Tourchstone::extens1bl)
  target_compile_definitions(mull-cpp PRIVATE MULL_WITH_TILLY)
endif()
set_target_properties(mull-cpp PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${mull_bin}/$<0:>"
  CXX_EXTENSIONS OFF)
add_custom_target(mull-cli DEPENDS mull-cpp)
set(mull_runtime "")
set(mull_runtime_install "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
  add_library(mull-mu3ac-cpp STATIC mu3ac/Runtime.cpp mu3ac/Main.cpp)
  set_target_properties(mull-mu3ac-cpp PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${mull_bin}/$<0:>"
    CXX_EXTENSIONS OFF)
  add_dependencies(mull-cli mull-mu3ac-cpp)
  set(mull_runtime "$<TARGET_FILE:mull-mu3ac-cpp>")
  file(RELATIVE_PATH mull_runtime_install "${CMAKE_INSTALL_FULL_LIBEXECDIR}/mull"
    "${CMAKE_INSTALL_FULL_LIBDIR}/firestone/${CMAKE_STATIC_LIBRARY_PREFIX}mull-mu3ac-cpp${CMAKE_STATIC_LIBRARY_SUFFIX}")
  install(TARGETS mull-mu3ac-cpp ARCHIVE DESTINATION "${mull_lib}")
endif()
find_package(Threads REQUIRED)
foreach(target IN ITEMS mull-cpp mull-mu3ac-cpp)
  if(TARGET ${target})
    target_compile_definitions(${target} PRIVATE LIBDSL_FIRESTONE=1)
    target_link_libraries(${target} PRIVATE Threads::Threads)
    if(TARGET Firestone::dsl)
      target_link_libraries(${target} PRIVATE Firestone::dsl)
    else()
      target_compile_features(${target} PRIVATE cxx_std_20)
    endif()
  endif()
endforeach()

file(RELATIVE_PATH mull_share_from_libexec "${CMAKE_INSTALL_FULL_LIBEXECDIR}/mull"
  "${CMAKE_INSTALL_FULL_DATADIR}/firestone/mull")
file(GENERATE OUTPUT "${mull_bin}/mull-config.json" CONTENT
  "{\"kind\":\"build\",\"cpp\":\"$<TARGET_FILE:mull-cpp>\",\"stdlib\":\"${CMAKE_CURRENT_SOURCE_DIR}/stdlib\",\"rules\":\"${mull_rules}\",\"isa\":\"${mull_isa}\",\"cpp_runtime\":\"${mull_runtime}\",\"cxx\":\"${CMAKE_CXX_COMPILER}\"}\n")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/mull-config-install.json"
  "{\"kind\":\"install\",\"cpp\":\"mull-cpp${CMAKE_EXECUTABLE_SUFFIX}\",\"stdlib\":\"${mull_share_from_libexec}/stdlib\",\"rules\":\"${mull_share_from_libexec}/rwbank\",\"isa\":\"${mull_share_from_libexec}/instr\",\"cpp_runtime\":\"${mull_runtime_install}\",\"cxx\":\"${CMAKE_CXX_COMPILER}\"}\n")

install(PROGRAMS "${mull_bin}/MuLL" DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(TARGETS mull-cpp RUNTIME DESTINATION "${mull_libexec}")
install(FILES "${mull_bin}/mull.py" DESTINATION "${mull_libexec}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/mull-config-install.json"
  DESTINATION "${mull_libexec}" RENAME mull-config.json)
install(DIRECTORY stdlib DESTINATION "${mull_share}" FILES_MATCHING PATTERN "Package.mull")
install(DIRECTORY "${mull_rules}" DESTINATION "${mull_share}" FILES_MATCHING PATTERN "*.sexpr")
install(FILES "${mull_isa}/amd64.isa" DESTINATION "${mull_share}/instr")
install(DIRECTORY "${mull_isa}/licenses" DESTINATION "${mull_share}/instr")
install(FILES cli/mull.1 DESTINATION "${CMAKE_INSTALL_MANDIR}/man1")
install(FILES cli/mull.5 DESTINATION "${CMAKE_INSTALL_MANDIR}/man5")

if(FIRESTONE_BUILD_TESTS)
  if(TARGET mull-mu3ac-cpp)
    set(mull_test_native --native)
  endif()
  add_test(NAME firestone.mull COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/cli/check.py" "${mull_bin}/MuLL" ${mull_test_native})
  set_tests_properties(firestone.mull PROPERTIES TIMEOUT 60)
endif()
