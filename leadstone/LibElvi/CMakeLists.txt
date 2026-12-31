cmake_minimum_required(VERSION 3.20)
project(LibElvi VERSION 0.1.0 LANGUAGES C CXX)

if(NOT UNIX)
    message(FATAL_ERROR "LibElvi requires a POSIX socket platform")
endif()

include(CTest)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(LIBELVI_WITH_EXTENS1BL "Enable Extens1bl script runtimes" ON)
get_filename_component(_libelvi_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(tomlplusplus CONFIG REQUIRED)
find_package(re2 CONFIG QUIET)
find_package(zstd CONFIG QUIET)
find_path(DOMHTTP_JSON_INCLUDE_DIR nlohmann/json.hpp HINTS
    "${_libelvi_root}/third_party/nlohmann-json/single_include"
    "${_libelvi_root}/third_party/openaipp/third_party/nlohmann-json/single_include"
    REQUIRED)

if(NOT TARGET LibEvt::evt)
    find_package(LibEvt CONFIG QUIET)
endif()
if(NOT TARGET LibEvt::evt)
    function(libelvi_add_libevt)
        set(BUILD_TESTING OFF)
        set(LIBEVT_BUILD_EXAMPLES OFF)
        set(LIBEVT_BUILD_FROOTY OFF)
        set(LIBEVT_WITH_EXTENS1BL OFF)
        set(CMAKE_INSTALL_DOCDIR "${CMAKE_INSTALL_DATAROOTDIR}/doc/LibEvt")
        add_subdirectory("${_libelvi_root}/leadstone/LibEvt" "${CMAKE_CURRENT_BINARY_DIR}/libevt")
    endfunction()
    libelvi_add_libevt()
endif()

if(LIBELVI_WITH_EXTENS1BL)
    if(NOT TARGET Tourchstone::extens1bl)
        find_package(Extens1bl CONFIG QUIET)
    endif()
    if(NOT TARGET Tourchstone::extens1bl)
        function(libelvi_add_extens1bl)
            set(BUILD_TESTING OFF)
            set(EXTENS1BL_BUILD_TESTS OFF)
            add_subdirectory("${_libelvi_root}/tourchstone/extens1bl" "${CMAKE_CURRENT_BINARY_DIR}/extens1bl")
        endfunction()
        libelvi_add_extens1bl()
    endif()
endif()

set(LUA_DIR "${_libelvi_root}/third_party/lua")
set(_lua_sources
    lapi.c lcode.c lctype.c ldebug.c ldo.c ldump.c lfunc.c lgc.c llex.c
    lmem.c lobject.c lopcodes.c lparser.c lstate.c lstring.c ltable.c ltm.c
    lundump.c lvm.c lzio.c lauxlib.c lbaselib.c lcorolib.c ldblib.c liolib.c
    lmathlib.c loadlib.c loslib.c lstrlib.c ltablib.c lutf8lib.c linit.c)
list(TRANSFORM _lua_sources PREPEND "${LUA_DIR}/")
add_library(domhttp_lua OBJECT ${_lua_sources})
set_target_properties(domhttp_lua PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_definitions(domhttp_lua PRIVATE LUA_USE_LINUX)
elseif(APPLE)
    target_compile_definitions(domhttp_lua PRIVATE LUA_USE_MACOSX)
endif()

file(RELATIVE_PATH _libelvi_bin_lib "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
if(APPLE)
    set(CMAKE_INSTALL_RPATH "@loader_path;@loader_path/${_libelvi_bin_lib}")
elseif(UNIX)
    set(CMAKE_INSTALL_RPATH "$ORIGIN;$ORIGIN/${_libelvi_bin_lib}")
endif()

add_library(domhttp_core STATIC
    src/request.cpp src/response.cpp src/router.cpp src/program.cpp src/runtime.cpp
    src/lua_runtime.cpp src/config.cpp src/mime.cpp src/template.cpp src/domhttp.cpp
    src/http_transport.cpp
    $<TARGET_OBJECTS:domhttp_lua>)
add_library(LibElvi::elvi ALIAS domhttp_core)
set_target_properties(domhttp_core PROPERTIES EXPORT_NAME elvi POSITION_INDEPENDENT_CODE ON)
target_compile_features(domhttp_core PUBLIC cxx_std_17 PRIVATE cxx_std_20)
target_include_directories(domhttp_core PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_include_directories(domhttp_core SYSTEM PRIVATE
    "${_libelvi_root}/third_party/cpp-httplib" "${DOMHTTP_JSON_INCLUDE_DIR}" "${LUA_DIR}")
target_compile_definitions(domhttp_core PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)
target_link_libraries(domhttp_core PRIVATE
    LibEvt::evt OpenSSL::SSL OpenSSL::Crypto Threads::Threads spdlog::spdlog tomlplusplus::tomlplusplus
    ${CMAKE_DL_LIBS})
if(UNIX)
    target_link_libraries(domhttp_core PRIVATE m)
endif()
if(LIBELVI_WITH_EXTENS1BL)
    target_sources(domhttp_core PRIVATE src/extens1bl_runtime.cpp)
    target_compile_definitions(domhttp_core PUBLIC LIBELVI_HAS_EXTENS1BL=1)
    target_link_libraries(domhttp_core PRIVATE Tourchstone::extens1bl)
endif()

set(LIBELVI_USE_RE2 OFF)
if(TARGET re2::re2)
    set(LIBELVI_USE_RE2 ON)
    target_compile_definitions(domhttp_core PRIVATE DOMHTTP_HAVE_RE2)
    target_link_libraries(domhttp_core PRIVATE re2::re2)
endif()

set(LIBELVI_USE_ZSTD OFF)
if(TARGET zstd::libzstd_shared)
    set(LIBELVI_USE_ZSTD ON)
    target_compile_definitions(domhttp_core PRIVATE DOMHTTP_HAVE_ZSTD)
    target_link_libraries(domhttp_core PRIVATE zstd::libzstd_shared)
elseif(TARGET zstd::libzstd_static)
    set(LIBELVI_USE_ZSTD ON)
    target_compile_definitions(domhttp_core PRIVATE DOMHTTP_HAVE_ZSTD)
    target_link_libraries(domhttp_core PRIVATE zstd::libzstd_static)
endif()

add_executable(domhttp src/main.cpp)
target_compile_features(domhttp PRIVATE cxx_std_20)
target_link_libraries(domhttp PRIVATE LibElvi::elvi spdlog::spdlog Threads::Threads)
add_executable(domhttpctl src/domhttpctl.cpp)
target_include_directories(domhttpctl SYSTEM PRIVATE "${LUA_DIR}")
target_link_libraries(domhttpctl PRIVATE LibElvi::elvi spdlog::spdlog tomlplusplus::tomlplusplus)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    foreach(_target domhttp_core domhttp domhttpctl)
        target_compile_options(${_target} PRIVATE -Wall -Wextra -Wpedantic)
    endforeach()
endif()

if(BUILD_TESTING)
    add_executable(libelvi_sdk_test tests/sdk.cpp)
    target_link_libraries(libelvi_sdk_test PRIVATE LibElvi::elvi)
    add_test(NAME libelvi.sdk COMMAND libelvi_sdk_test)
    set_tests_properties(libelvi.sdk PROPERTIES TIMEOUT 20)
    add_executable(libelvi_http_test tests/http.cpp)
    target_include_directories(libelvi_http_test SYSTEM PRIVATE "${_libelvi_root}/third_party/cpp-httplib")
    target_compile_definitions(libelvi_http_test PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)
    target_link_libraries(libelvi_http_test PRIVATE LibElvi::elvi Threads::Threads)
    add_test(NAME libelvi.http COMMAND libelvi_http_test "${CMAKE_CURRENT_SOURCE_DIR}/programs")
    set_tests_properties(libelvi.http PROPERTIES TIMEOUT 20)
    if(LIBELVI_WITH_EXTENS1BL)
        add_executable(libelvi_extens1bl_test tests/extens1bl_runtime.cpp)
        target_compile_features(libelvi_extens1bl_test PRIVATE cxx_std_20)
        target_link_libraries(libelvi_extens1bl_test PRIVATE LibElvi::elvi Threads::Threads)
        add_test(NAME libelvi.extens1bl COMMAND libelvi_extens1bl_test "${CMAKE_CURRENT_SOURCE_DIR}/programs")
        set_tests_properties(libelvi.extens1bl PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
    endif()
endif()

install(TARGETS domhttp domhttpctl RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(TARGETS domhttp_core EXPORT LibElviTargets ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(FILES README.md domhttp.toml DESTINATION "${CMAKE_INSTALL_DOCDIR}")
install(FILES examples/embedded.cpp DESTINATION "${CMAKE_INSTALL_DOCDIR}/examples")
install(FILES programs/Extens1bl.md DESTINATION "${CMAKE_INSTALL_DOCDIR}/programs")
install(DIRECTORY programs/ DESTINATION "${CMAKE_INSTALL_DATADIR}/libelvi/programs")
install(FILES systemd/domhttp.service DESTINATION "${CMAKE_INSTALL_LIBDIR}/systemd/system")

set(_libelvi_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/LibElvi")
configure_package_config_file(cmake/LibElviConfig.cmake.in LibElviConfig.cmake
    INSTALL_DESTINATION "${_libelvi_package_dir}")
write_basic_package_version_file(LibElviConfigVersion.cmake COMPATIBILITY SameMajorVersion)
install(EXPORT LibElviTargets NAMESPACE LibElvi:: DESTINATION "${_libelvi_package_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/LibElviConfig.cmake"
              "${CMAKE_CURRENT_BINARY_DIR}/LibElviConfigVersion.cmake"
    DESTINATION "${_libelvi_package_dir}")
