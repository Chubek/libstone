cmake_minimum_required(VERSION 3.20)
project(dompod VERSION 0.1.0 LANGUAGES C CXX)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 17)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════
#  Options
# ═══════════════════════════════════════════════════════════════════

option(DOMPOD_BUILD_TESTS "Build DomPOD tests" OFF)
option(DOMPOD_BUILD_PLUGINS "Build plugin support" ON)
option(DOMPOD_BUILD_LUA "Build Lua extension support" OFF)

# ═══════════════════════════════════════════════════════════════════
#  Third-party library paths
# ═══════════════════════════════════════════════════════════════════

set(THIRD_PARTY ${CMAKE_SOURCE_DIR}/third_party)

set(CPP_HTTPLIB_DIR    ${THIRD_PARTY}/cpp-httplib)
set(DYNALO_DIR         ${THIRD_PARTY}/dynalo)
set(FMTLIB_DIR         ${THIRD_PARTY}/fmtlib)
set(GLOBPP_DIR         ${THIRD_PARTY}/globpp)
set(JEMALLOC_DIR       ${THIRD_PARTY}/jemalloc)
set(LIBCAP_NG_DIR      ${THIRD_PARTY}/libcap-ng)
set(LIBCGROUP_DIR      ${THIRD_PARTY}/libcgroup)
set(LIBMNL_DIR         ${THIRD_PARTY}/libmnl)
set(LIBOCISPEC_DIR     ${THIRD_PARTY}/libocispec)
set(LIBSECCOMP_DIR     ${THIRD_PARTY}/libseccomp)
set(LIBSELINUX_DIR     ${THIRD_PARTY}/libselinux)
set(LIBSLIRP_DIR       ${THIRD_PARTY}/libslirp)
set(LMDBXX_DIR         ${THIRD_PARTY}/lmdbxx)
set(LUA_DIR            ${THIRD_PARTY}/lua)
set(NLOHMANN_JSON_DIR  ${THIRD_PARTY}/nlohmann-json)
set(MPC_DIR            ${THIRD_PARTY}/mpc)
set(SOL2_DIR           ${THIRD_PARTY}/sol2)
set(SPDLOG_DIR         ${THIRD_PARTY}/spdlog)
set(SUBPROCESS_H_DIR   ${THIRD_PARTY}/subprocess.h)
set(TASKFLOW_DIR       ${THIRD_PARTY}/taskflow)
set(TOMLPLUSPLUS_DIR   ${THIRD_PARTY}/tomlplusplus)
set(UTIL_LINUX_DIR     ${THIRD_PARTY}/util-linux)
set(XXHASH_DIR         ${THIRD_PARTY}/xxHash)
set(YAML_CPP_DIR       ${THIRD_PARTY}/yaml-cpp)
set(ZSTD_DIR           ${THIRD_PARTY}/zstd)

# ═══════════════════════════════════════════════════════════════════
#  fmtlib + spdlog (shared across all subsystems)
# ═══════════════════════════════════════════════════════════════════

set(DOMPOD_BUILD_SHARED_LIBS_SAVED "${BUILD_SHARED_LIBS}")
set(BUILD_SHARED_LIBS OFF)
set(FMT_INSTALL  OFF CACHE BOOL "" FORCE)
set(FMT_TEST     OFF CACHE BOOL "" FORCE)
set(FMT_DOC      OFF CACHE BOOL "" FORCE)
if(NOT TARGET fmt)
    add_subdirectory(${FMTLIB_DIR} ${CMAKE_BINARY_DIR}/third_party/fmtlib EXCLUDE_FROM_ALL)
endif()
set(SPDLOG_BUILD_ALL    OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS  OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(SPDLOG_FMT_EXTERNAL ON CACHE BOOL "" FORCE)
if(NOT TARGET spdlog)
    add_subdirectory(${SPDLOG_DIR} ${CMAKE_BINARY_DIR}/third_party/spdlog EXCLUDE_FROM_ALL)
endif()
set(BUILD_SHARED_LIBS "${DOMPOD_BUILD_SHARED_LIBS_SAVED}")
unset(DOMPOD_BUILD_SHARED_LIBS_SAVED)

# ═══════════════════════════════════════════════════════════════════
#  Third-party CMake subdirectories
# ═══════════════════════════════════════════════════════════════════

foreach(DOMPOD_TP_CMAKE_DIR
        libcap-ng libcgroup libmnl libseccomp libselinux
        util-linux libslirp zstd)
    if("${DOMPOD_TP_CMAKE_DIR}" STREQUAL "libcap-ng")
        if(EXISTS "${THIRD_PARTY}/libcap-ng/CMakeLists.txt" AND NOT TARGET libcap_ng_static)
            add_subdirectory(
                "${THIRD_PARTY}/libcap-ng"
                "${CMAKE_BINARY_DIR}/third_party/libcap-ng"
                EXCLUDE_FROM_ALL
            )
        endif()
    elseif("${DOMPOD_TP_CMAKE_DIR}" STREQUAL "libcgroup")
        if(EXISTS "${THIRD_PARTY}/libcgroup/CMakeLists.txt" AND NOT TARGET libcgroup_static)
            add_subdirectory(
                "${THIRD_PARTY}/libcgroup"
                "${CMAKE_BINARY_DIR}/third_party/libcgroup"
                EXCLUDE_FROM_ALL
            )
        endif()
    elseif("${DOMPOD_TP_CMAKE_DIR}" STREQUAL "libmnl")
        if(EXISTS "${THIRD_PARTY}/libmnl/CMakeLists.txt" AND NOT TARGET libmnl_static)
            add_subdirectory(
                "${THIRD_PARTY}/libmnl"
                "${CMAKE_BINARY_DIR}/third_party/libmnl"
                EXCLUDE_FROM_ALL
            )
        endif()
    elseif("${DOMPOD_TP_CMAKE_DIR}" STREQUAL "libseccomp")
        if(EXISTS "${THIRD_PARTY}/libseccomp/CMakeLists.txt" AND NOT TARGET libseccomp_static)
            add_subdirectory(
                "${THIRD_PARTY}/libseccomp"
                "${CMAKE_BINARY_DIR}/third_party/libseccomp"
                EXCLUDE_FROM_ALL
            )
        endif()
    elseif("${DOMPOD_TP_CMAKE_DIR}" STREQUAL "libselinux")
        if(EXISTS "${THIRD_PARTY}/libselinux/CMakeLists.txt" AND NOT TARGET libselinux_static)
            add_subdirectory(
                "${THIRD_PARTY}/libselinux"
                "${CMAKE_BINARY_DIR}/third_party/libselinux"
                EXCLUDE_FROM_ALL
            )
        endif()
    elseif("${DOMPOD_TP_CMAKE_DIR}" STREQUAL "util-linux")
        if(EXISTS "${THIRD_PARTY}/util-linux/CMakeLists.txt" AND NOT TARGET libuuid_static)
            add_subdirectory(
                "${THIRD_PARTY}/util-linux"
                "${CMAKE_BINARY_DIR}/third_party/util-linux"
                EXCLUDE_FROM_ALL
            )
        endif()
    elseif("${DOMPOD_TP_CMAKE_DIR}" STREQUAL "libslirp")
        if(EXISTS "${THIRD_PARTY}/libslirp/CMakeLists.txt" AND NOT TARGET libslirp_static)
            add_subdirectory(
                "${THIRD_PARTY}/libslirp"
                "${CMAKE_BINARY_DIR}/third_party/libslirp"
                EXCLUDE_FROM_ALL
            )
        endif()
    elseif("${DOMPOD_TP_CMAKE_DIR}" STREQUAL "zstd")
        if(EXISTS "${THIRD_PARTY}/zstd/CMakeLists.txt" AND NOT TARGET libzstd_static)
            add_subdirectory(
                "${THIRD_PARTY}/zstd"
                "${CMAKE_BINARY_DIR}/third_party/zstd"
                EXCLUDE_FROM_ALL
            )
        endif()
    endif()
endforeach()

# These vendored projects ship Autotools/Meson build files upstream, but DomPOD
# consumes them as CMake targets.  Keep their CMake adapters in-tree so that
# dependency discovery and generated headers are handled consistently.
foreach(DOMPOD_TP_CMAKE_DIR jemalloc libocispec)
    if(EXISTS "${THIRD_PARTY}/${DOMPOD_TP_CMAKE_DIR}/CMakeLists.txt")
        add_subdirectory(
            "${THIRD_PARTY}/${DOMPOD_TP_CMAKE_DIR}"
            "${CMAKE_BINARY_DIR}/third_party/${DOMPOD_TP_CMAKE_DIR}"
            EXCLUDE_FROM_ALL
        )
    endif()
endforeach()

# ═══════════════════════════════════════════════════════════════════
#  yaml-cpp
# ═══════════════════════════════════════════════════════════════════

if(EXISTS "${YAML_CPP_DIR}/CMakeLists.txt")
    set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
    set(YAML_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    if(NOT TARGET yaml-cpp)
        add_subdirectory(${YAML_CPP_DIR} ${CMAKE_BINARY_DIR}/third_party/yaml-cpp EXCLUDE_FROM_ALL)
    endif()
endif()

# ═══════════════════════════════════════════════════════════════════
#  Lua
# ═══════════════════════════════════════════════════════════════════

if(DOMPOD_BUILD_LUA AND NOT TARGET lua_static)
    file(GLOB LUA_SOURCES
        ${LUA_DIR}/lapi.c ${LUA_DIR}/lauxlib.c ${LUA_DIR}/lbaselib.c
        ${LUA_DIR}/lcode.c ${LUA_DIR}/lcorolib.c ${LUA_DIR}/lctype.c
        ${LUA_DIR}/ldblib.c ${LUA_DIR}/ldebug.c ${LUA_DIR}/ldo.c
        ${LUA_DIR}/ldump.c ${LUA_DIR}/lfunc.c ${LUA_DIR}/lgc.c
        ${LUA_DIR}/linit.c ${LUA_DIR}/liolib.c ${LUA_DIR}/llex.c
        ${LUA_DIR}/lmathlib.c ${LUA_DIR}/lmem.c ${LUA_DIR}/loadlib.c
        ${LUA_DIR}/lobject.c ${LUA_DIR}/lopcodes.c ${LUA_DIR}/loslib.c
        ${LUA_DIR}/lparser.c ${LUA_DIR}/lstate.c ${LUA_DIR}/lstring.c
        ${LUA_DIR}/lstrlib.c ${LUA_DIR}/ltable.c ${LUA_DIR}/ltablib.c
        ${LUA_DIR}/ltm.c ${LUA_DIR}/lundump.c ${LUA_DIR}/lutf8lib.c
        ${LUA_DIR}/lvm.c ${LUA_DIR}/lzio.c
    )
    add_library(lua_static STATIC ${LUA_SOURCES})
    target_include_directories(lua_static PUBLIC ${LUA_DIR})
    target_compile_definitions(lua_static PRIVATE
        LUA_COMPAT_5_3
        _GNU_SOURCE
    )
    if(UNIX AND NOT APPLE)
        target_link_libraries(lua_static PUBLIC m dl)
    elseif(APPLE)
        target_link_libraries(lua_static PUBLIC m)
    endif()
endif()

# ═══════════════════════════════════════════════════════════════════
#  xxHash
# ═══════════════════════════════════════════════════════════════════

if(NOT TARGET xxhash_static)
    add_library(xxhash_static STATIC
        ${XXHASH_DIR}/xxhash.c
        ${XXHASH_DIR}/xxh_x86dispatch.c
    )
    target_include_directories(xxhash_static PUBLIC ${XXHASH_DIR})
    target_compile_definitions(xxhash_static PRIVATE XXH_PRIVATE_API)
endif()

# ═══════════════════════════════════════════════════════════════════
#  libocispec
# ═══════════════════════════════════════════════════════════════════

if(NOT TARGET libocispec_static)
    set(LIBOCISPEC_SRC_DIR ${LIBOCISPEC_DIR}/src/ocispec)
    add_library(libocispec_static STATIC
        ${LIBOCISPEC_SRC_DIR}/json_common.c
        ${LIBOCISPEC_SRC_DIR}/read-file.c
        ${LIBOCISPEC_SRC_DIR}/validate.c
    )
    target_include_directories(libocispec_static PUBLIC
        ${LIBOCISPEC_SRC_DIR}
        ${LIBOCISPEC_DIR}/yajl/src/api
    )
    target_compile_definitions(libocispec_static PRIVATE _GNU_SOURCE)
    file(GLOB YAJL_SOURCES
        ${LIBOCISPEC_DIR}/yajl/src/*.c
    )
    target_sources(libocispec_static PRIVATE ${YAJL_SOURCES})
    target_include_directories(libocispec_static PRIVATE
        ${LIBOCISPEC_DIR}/yajl/src
    )
endif()

# ═══════════════════════════════════════════════════════════════════
#  libcap-ng
# ═══════════════════════════════════════════════════════════════════

if(NOT TARGET libcap_ng_static)
    add_library(libcap_ng_static STATIC
        ${LIBCAP_NG_DIR}/src/cap-ng.c
        ${LIBCAP_NG_DIR}/src/lookup_table.c
    )
    target_include_directories(libcap_ng_static PUBLIC ${LIBCAP_NG_DIR}/src)
    target_compile_definitions(libcap_ng_static PRIVATE _GNU_SOURCE)
endif()

# ═══════════════════════════════════════════════════════════════════
#  libcgroup
# ═══════════════════════════════════════════════════════════════════

if(NOT TARGET libcgroup_static)
    file(GLOB_RECURSE LIBCGROUP_SOURCES
        ${LIBCGROUP_DIR}/src/*.c
    )
    list(FILTER LIBCGROUP_SOURCES EXCLUDE REGEX ".*/test.*")
    list(FILTER LIBCGROUP_SOURCES EXCLUDE REGEX ".*/tools/.*")
    add_library(libcgroup_static STATIC ${LIBCGROUP_SOURCES})
    target_include_directories(libcgroup_static PUBLIC
        ${LIBCGROUP_DIR}/include
        ${LIBCGROUP_DIR}/src
    )
    target_compile_definitions(libcgroup_static PRIVATE _GNU_SOURCE)
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(PAM pam QUIET)
    endif()
    if(PAM_FOUND)
        target_include_directories(libcgroup_static PRIVATE ${PAM_INCLUDE_DIRS})
        target_link_libraries(libcgroup_static PUBLIC ${PAM_LIBRARIES})
    endif()
endif()

# ═══════════════════════════════════════════════════════════════════
#  libseccomp
# ═══════════════════════════════════════════════════════════════════

if(NOT TARGET libseccomp_static)
    file(GLOB_RECURSE LIBSECCOMP_SOURCES
        ${LIBSECCOMP_DIR}/src/*.c
    )
    list(FILTER LIBSECCOMP_SOURCES EXCLUDE REGEX ".*/test.*")
    list(FILTER LIBSECCOMP_SOURCES EXCLUDE REGEX ".*/tools/.*")
    add_library(libseccomp_static STATIC ${LIBSECCOMP_SOURCES})
    target_include_directories(libseccomp_static PUBLIC
        ${LIBSECCOMP_DIR}/include
        ${LIBSECCOMP_DIR}/src
    )
    target_compile_definitions(libseccomp_static PRIVATE _GNU_SOURCE)
endif()

# ═══════════════════════════════════════════════════════════════════
#  libselinux
# ═══════════════════════════════════════════════════════════════════

if(NOT TARGET libselinux_static)
    file(GLOB LIBSELINUX_SOURCES
        ${LIBSELINUX_DIR}/src/*.c
    )
    list(FILTER LIBSELINUX_SOURCES EXCLUDE REGEX ".*/test.*")
    add_library(libselinux_static STATIC ${LIBSELINUX_SOURCES})
    target_include_directories(libselinux_static PUBLIC
        ${LIBSELINUX_DIR}/include
        ${LIBSELINUX_DIR}/src
    )
    target_compile_definitions(libselinux_static PRIVATE
        _GNU_SOURCE
        AUDITD_LOG_TAG=0
    )
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(PCRE2 libpcre2-8 QUIET)
    endif()
    if(PCRE2_FOUND)
        target_link_libraries(libselinux_static PUBLIC ${PCRE2_LIBRARIES})
    endif()
endif()

# ═══════════════════════════════════════════════════════════════════
#  libslirp
# ═══════════════════════════════════════════════════════════════════

if(NOT TARGET libslirp_static)
    file(GLOB LIBSLIRP_SOURCES
        ${LIBSLIRP_DIR}/src/*.c
    )
    add_library(libslirp_static STATIC ${LIBSLIRP_SOURCES})
    target_include_directories(libslirp_static PUBLIC
        ${LIBSLIRP_DIR}/src
    )
    target_compile_definitions(libslirp_static PRIVATE
        _GNU_SOURCE
        SLIRP_MAJOR_VERSION=4
        SLIRP_MINOR_VERSION=7
        SLIRP_MICRO_VERSION=0
    )
    target_link_libraries(libslirp_static PUBLIC glib-2.0)
endif()

# ═══════════════════════════════════════════════════════════════════
#  jemalloc
# ═══════════════════════════════════════════════════════════════════

if(NOT TARGET jemalloc_static)
    file(GLOB_RECURSE JEMALLOC_SOURCES
        ${JEMALLOC_DIR}/src/*.c
    )
    list(FILTER JEMALLOC_SOURCES EXCLUDE REGEX ".*/test/.*")
    add_library(jemalloc_static STATIC ${JEMALLOC_SOURCES})
    target_include_directories(jemalloc_static PUBLIC
        ${JEMALLOC_DIR}/include
    )
    target_include_directories(jemalloc_static PRIVATE
        ${JEMALLOC_DIR}/src
    )
    target_compile_definitions(jemalloc_static PRIVATE
        _GNU_SOURCE
        JEMALLOC_NO_PRIVATE_NAMESPACE
    )
    find_package(Threads QUIET)
    if(Threads_FOUND)
        target_link_libraries(jemalloc_static PUBLIC Threads::Threads)
    endif()
endif()

# ═══════════════════════════════════════════════════════════════════
#  dompod core library
# ═══════════════════════════════════════════════════════════════════

set(DOMPOD_CORE_SOURCES
    src/cli/app.cpp
    src/cli/formatter.cpp
    src/cli/commands/run.cpp
    src/cli/commands/pull.cpp
    src/cli/commands/build.cpp
    src/cli/commands/images.cpp
    src/cli/commands/ps.cpp
    src/cli/commands/exec.cpp
    src/cli/commands/rm.cpp
    src/cli/commands/compose.cpp
    src/config/config.cpp
    src/util/file.cpp
    src/util/logging.cpp
    src/util/string.cpp
    src/compose/compose_parser.cpp
    src/compose/compose_engine.cpp
    src/compose/dependency_graph.cpp
    src/image/builder.cpp
    src/image/distribution.cpp
    src/image/manifest.cpp
    src/image/parser_podfile.cpp
    src/image/storage.cpp
    src/runtime/cgroup.cpp
    src/runtime/container.cpp
    src/runtime/hooks.cpp
    src/runtime/namespaces.cpp
    src/runtime/process.cpp
    src/runtime/seccomp.cpp
    src/runtime/selinux.cpp
    src/plugin/loader.cpp
    src/plugin/manager.cpp
    src/lua/bindings.cpp
    src/lua/engine.cpp
    src/lua/sandbox.cpp
    src/network/bridge.cpp
    src/network/port_forward.cpp
    src/network/slirp.cpp
    src/storage/layer.cpp
    src/storage/overlay.cpp
    src/storage/volume.cpp
    ${MPC_DIR}/mpc.c
)

add_library(dompod_core STATIC ${DOMPOD_CORE_SOURCES})
set_source_files_properties(src/runtime/container.cpp PROPERTIES COMPILE_OPTIONS "-O0")

target_include_directories(dompod_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CPP_HTTPLIB_DIR}
        ${DYNALO_DIR}/include
        ${FMTLIB_DIR}/include
        ${GLOBPP_DIR}/include
        ${GLOBPP_DIR}/single_include
        ${JEMALLOC_DIR}/include
        ${LIBCAP_NG_DIR}/src
        ${LIBCGROUP_DIR}/include
        ${LIBCGROUP_DIR}/src
        ${LIBMNL_DIR}/include
        ${LIBOCISPEC_DIR}/src/ocispec
        ${LIBSECCOMP_DIR}/include
        ${LIBSECCOMP_DIR}/src
        ${LIBSELINUX_DIR}/include
        ${LIBSELINUX_DIR}/src
        ${LIBSLIRP_DIR}/src
        ${LMDBXX_DIR}
        ${LUA_DIR}
        ${NLOHMANN_JSON_DIR}/include
        ${MPC_DIR}
        ${SOL2_DIR}/include
        ${SPDLOG_DIR}/include
        ${SUBPROCESS_H_DIR}
        ${TASKFLOW_DIR}
        ${TOMLPLUSPLUS_DIR}
        ${XXHASH_DIR}
        ${YAML_CPP_DIR}/include
        ${ZSTD_DIR}/lib
        ${ZSTD_DIR}/lib/common
)

target_compile_definitions(dompod_core PRIVATE
    _GNU_SOURCE
    DOMPOD_VERSION="${PROJECT_VERSION}"
)

target_link_libraries(dompod_core
    PUBLIC
        libocispec_static
        libcap_ng_static
        libcgroup_static
        libseccomp_static
        libselinux_static
        libslirp_static
        xxhash_static
        yaml-cpp
        spdlog::spdlog
        fmt::fmt
        OpenSSL::Crypto
        dl
)

if(DOMPOD_BUILD_LUA)
    target_compile_definitions(dompod_core PRIVATE DOMPOD_HAS_LUA)
    target_link_libraries(dompod_core PUBLIC lua_static)
endif()

if(DOMPOD_BUILD_PLUGINS)
    target_compile_definitions(dompod_core PRIVATE DOMPOD_HAS_PLUGINS)
endif()

# ═══════════════════════════════════════════════════════════════════
#  dompod CLI executable
# ═══════════════════════════════════════════════════════════════════

add_executable(dompod src/main.cpp)

target_include_directories(dompod
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${FMTLIB_DIR}/include
        ${SPDLOG_DIR}/include
        ${TOMLPLUSPLUS_DIR}
)

target_compile_features(dompod PRIVATE cxx_std_20)

target_compile_definitions(dompod PRIVATE
    _GNU_SOURCE
    DOMPOD_VERSION="${PROJECT_VERSION}"
)

target_link_libraries(dompod
    dompod_core
)

# ═══════════════════════════════════════════════════════════════════
#  Compiler warnings
# ═══════════════════════════════════════════════════════════════════

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(dompod_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(dompod PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ═══════════════════════════════════════════════════════════════════
#  Install rules
# ═══════════════════════════════════════════════════════════════════

include(GNUInstallDirs)

install(TARGETS dompod
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(TARGETS dompod_core
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

# ═══════════════════════════════════════════════════════════════════
#  Tests
# ═══════════════════════════════════════════════════════════════════

if(DOMPOD_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
