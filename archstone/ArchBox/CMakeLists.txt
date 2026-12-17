cmake_minimum_required(VERSION 3.20)
project(ArchBox VERSION 1.0.0 LANGUAGES C CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "ArchBox requires Linux")
endif()

include(../../cmake/LibstoneBuild.cmake)
include(CMakePackageConfigHelpers)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ArchBox.conf)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/ArchBox.conf" ARCHBOX_DEFAULT_CONFIG)
configure_file(cmake/archbox_default_config.hpp.in archbox_default_config.hpp @ONLY)
find_package(FLEX REQUIRED)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(ARCHBOX_SYSTEMD REQUIRED IMPORTED_TARGET "libsystemd>=246")
pkg_check_modules(ARCHBOX_LIBBPF QUIET IMPORTED_TARGET "libbpf>=1.0")
find_program(ARCHBOX_BPF_CLANG NAMES clang clang-23 clang-22 clang-21 clang-20 clang-19 clang-18)
set(ARCHBOX_PREBUILT_BPF "" CACHE FILEPATH "Trusted prebuilt archbox.bpf.o from this source tree")
set(archbox_ebpf_default OFF)
if(ARCHBOX_BPF_CLANG)
  execute_process(COMMAND "${ARCHBOX_BPF_CLANG}" --print-targets
    OUTPUT_VARIABLE archbox_clang_targets ERROR_QUIET)
endif()
if(ARCHBOX_LIBBPF_FOUND AND (ARCHBOX_PREBUILT_BPF OR archbox_clang_targets MATCHES "bpf(el|eb)?[ \t]+-"))
  set(archbox_ebpf_default ON)
endif()
option(ARCHBOX_ENABLE_EBPF "Build the ArchBox cgroup eBPF backend" "${archbox_ebpf_default}")

if(NOT TARGET Sandstone::ObjChain)
  function(archbox_add_objchain)
    set(OBJCHAIN_WITH_XTL OFF)
    set(OBJCHAIN_BUILD_TESTS OFF)
    add_subdirectory("${LIBSTONE_SOURCE_DIR}/sandstone/objchain"
      "${CMAKE_CURRENT_BINARY_DIR}/objchain" EXCLUDE_FROM_ALL)
  endfunction()
  archbox_add_objchain()
endif()

set(archbox_confuse "${LIBSTONE_SOURCE_DIR}/third_party/libconfuse/src")
flex_target(ArchBoxConfuse "${archbox_confuse}/lexer.l" "${CMAKE_CURRENT_BINARY_DIR}/confuse-lexer.c"
  COMPILE_FLAGS "-Pcfg_yy")
add_library(archbox_confuse STATIC "${archbox_confuse}/confuse.c" ${FLEX_ArchBoxConfuse_OUTPUTS})
target_compile_definitions(archbox_confuse PRIVATE
  _GNU_SOURCE HAVE_UNISTD_H HAVE_SYS_STAT_H HAVE_STRINGS_H HAVE_STRING_H
  HAVE_FMEMOPEN HAVE_REALLOCARRAY HAVE_STRCASECMP HAVE_STRDUP HAVE_STRNDUP
  PACKAGE_VERSION="3.3" PACKAGE_STRING="libConfuse")
target_include_directories(archbox_confuse PUBLIC "${archbox_confuse}")
set_target_properties(archbox_confuse PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)

add_library(archbox_library SHARED
  src/api.cpp src/config.cpp src/scripts.cpp src/larchbox_mune.c src/plugins.cpp
  src/launch.cpp src/millstone_namespace.c src/bpf_sandbox.cpp src/bus.cpp)
add_library(ArchBox::archbox ALIAS archbox_library)
target_compile_features(archbox_library PRIVATE c_std_11 cxx_std_20)
target_compile_definitions(archbox_library PRIVATE _GNU_SOURCE)
target_include_directories(archbox_library
  PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
         "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
  PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(archbox_library SYSTEM PRIVATE "${LIBSTONE_SOURCE_DIR}/millstone/kernels")
target_link_libraries(archbox_library PRIVATE archbox_confuse Sandstone::ObjChain
  PkgConfig::ARCHBOX_SYSTEMD Threads::Threads ${CMAKE_DL_LIBS} m)
if(ARCHBOX_ENABLE_EBPF)
  if(NOT ARCHBOX_LIBBPF_FOUND)
    message(FATAL_ERROR "The ArchBox eBPF backend requires libbpf >= 1.0")
  endif()
  if(ARCHBOX_PREBUILT_BPF)
    get_filename_component(archbox_bpf_object "${ARCHBOX_PREBUILT_BPF}" ABSOLUTE)
    if(NOT EXISTS "${archbox_bpf_object}")
      message(FATAL_ERROR "ArchBox BPF object does not exist: ${archbox_bpf_object}")
    endif()
  else()
    if(NOT archbox_clang_targets MATCHES "bpf(el|eb)?[ \t]+-")
      message(FATAL_ERROR "Set ARCHBOX_BPF_CLANG to a BPF-capable Clang or provide ARCHBOX_PREBUILT_BPF")
    endif()
    set(archbox_bpf_target bpfel)
    if(CMAKE_C_BYTE_ORDER STREQUAL "BIG_ENDIAN")
      set(archbox_bpf_target bpfeb)
    endif()
    set(archbox_bpf_includes)
    if(CMAKE_SYSROOT)
      list(APPEND archbox_bpf_includes "--sysroot=${CMAKE_SYSROOT}")
    endif()
    if(CMAKE_LIBRARY_ARCHITECTURE)
      list(APPEND archbox_bpf_includes "-I${CMAKE_SYSROOT}/usr/include/${CMAKE_LIBRARY_ARCHITECTURE}")
    endif()
    set(archbox_bpf_object "${CMAKE_CURRENT_BINARY_DIR}/built-archbox.bpf.o")
    add_custom_command(OUTPUT "${archbox_bpf_object}"
      COMMAND "${ARCHBOX_BPF_CLANG}" -target "${archbox_bpf_target}" -O2 -g
              ${archbox_bpf_includes} ${ARCHBOX_LIBBPF_CFLAGS}
              -c "${CMAKE_CURRENT_SOURCE_DIR}/bpf/archbox.bpf.c" -o "${archbox_bpf_object}"
      DEPENDS bpf/archbox.bpf.c bpf/policy.h VERBATIM)
  endif()
  add_custom_target(archbox_bpf_policy DEPENDS "${archbox_bpf_object}")
  add_dependencies(archbox_library archbox_bpf_policy)
  set_property(TARGET archbox_library APPEND PROPERTY LINK_DEPENDS "${archbox_bpf_object}")
  add_custom_command(TARGET archbox_library POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:archbox_library>/archbox-policy"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${archbox_bpf_object}"
            "$<TARGET_FILE_DIR:archbox_library>/archbox-policy/archbox.bpf.o"
    VERBATIM)
  install(FILES "${archbox_bpf_object}" RENAME archbox.bpf.o
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/archbox-policy")
  target_compile_definitions(archbox_library PRIVATE ARCHBOX_WITH_EBPF)
  target_link_libraries(archbox_library PRIVATE PkgConfig::ARCHBOX_LIBBPF)
else()
  message(STATUS "ArchBox eBPF support disabled (ARCHBOX_ENABLE_EBPF=OFF)")
endif()
set_target_properties(archbox_library PROPERTIES OUTPUT_NAME archbox EXPORT_NAME archbox
  VERSION ${PROJECT_VERSION} SOVERSION 1 C_VISIBILITY_PRESET hidden
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES INSTALL_RPATH "$ORIGIN")
target_link_options(archbox_library PRIVATE
  "LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/archbox.map"
  "LINKER:--no-undefined"
  "LINKER:-z,now")
set_property(TARGET archbox_library APPEND PROPERTY LINK_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/archbox.map")
libstone_warnings(archbox_library)

add_library(archbox_cpp INTERFACE)
add_library(ArchBox::cpp ALIAS archbox_cpp)
set_target_properties(archbox_cpp PROPERTIES EXPORT_NAME cpp)
target_link_libraries(archbox_cpp INTERFACE ArchBox::archbox)
target_compile_features(archbox_cpp INTERFACE cxx_std_20)

if(LIBSTONE_BUILD_TOOLS)
  add_executable(archbox src/main.cpp)
  target_compile_definitions(archbox PRIVATE ARCHBOX_VERSION="${PROJECT_VERSION}")
  target_link_libraries(archbox PRIVATE ArchBox::archbox)
  if(NOT IS_ABSOLUTE "${CMAKE_INSTALL_BINDIR}" AND NOT IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
    file(RELATIVE_PATH archbox_lib_from_bin "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
    set_target_properties(archbox PROPERTIES INSTALL_RPATH "$ORIGIN/${archbox_lib_from_bin}")
  endif()
  libstone_warnings(archbox)
  install(TARGETS archbox RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  if(LIBSTONE_BUILD_TESTS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    foreach(archbox_test IN ITEMS config launch)
      add_test(NAME "archbox.${archbox_test}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli.py"
                "$<TARGET_FILE:archbox>" "${archbox_test}")
      set_tests_properties("archbox.${archbox_test}" PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
    endforeach()
    add_library(archbox_test_plugin SHARED tests/plugin.c)
    target_include_directories(archbox_test_plugin PRIVATE include)
    add_library(archbox_test_dependency_only MODULE tests/plugin_without_entry.c)
    target_link_libraries(archbox_test_dependency_only PRIVATE archbox_test_plugin)
    add_library(archbox_test_data_symbol MODULE tests/plugin_without_entry.c)
    target_compile_definitions(archbox_test_data_symbol PRIVATE ARCHBOX_TEST_DATA_SYMBOL)
    add_test(NAME archbox.plugins
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli.py"
              "$<TARGET_FILE:archbox>" plugins "$<TARGET_FILE:archbox_test_plugin>"
              "$<TARGET_FILE:archbox_test_dependency_only>" "$<TARGET_FILE:archbox_test_data_symbol>")
    set_tests_properties(archbox.plugins PROPERTIES TIMEOUT 20)
  endif()
endif()

install(TARGETS archbox_library archbox_cpp EXPORT ArchBoxTargets
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/archbox DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES ArchBox.conf DESTINATION "${CMAKE_INSTALL_DATADIR}/archbox")
install(EXPORT ArchBoxTargets NAMESPACE ArchBox:: DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/ArchBox")
configure_package_config_file(cmake/ArchBoxConfig.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/ArchBoxConfig.cmake"
  INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/ArchBox")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/ArchBoxConfigVersion.cmake"
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/ArchBoxConfig.cmake"
              "${CMAKE_CURRENT_BINARY_DIR}/ArchBoxConfigVersion.cmake"
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/ArchBox")
