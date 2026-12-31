cmake_minimum_required(VERSION 3.15)
project(domhttp VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(DOMHTTP_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)

find_package(OpenSSL REQUIRED)
find_path(DOMHTTP_ZSTD_INCLUDE_DIR zstd.h
    PATHS ${DOMHTTP_ROOT}/third_party/zstd/lib
)
find_library(DOMHTTP_ZSTD_LIBRARY NAMES zstd)
find_path(DOMHTTP_RE2_INCLUDE_DIR re2/re2.h
    PATHS ${DOMHTTP_ROOT}/third_party/re2
)
find_library(DOMHTTP_RE2_LIBRARY NAMES re2)

# --- Third-party dependencies ---

# cpp-httplib (header-only HTTP server)
set(HTTPLIB_DIR ${DOMHTTP_ROOT}/third_party/cpp-httplib)

# sol2 (header-only Lua bindings)
set(SOL2_DIR ${DOMHTTP_ROOT}/third_party/sol2/include)

# nlohmann-json (header-only JSON)
set(JSON_DIR ${DOMHTTP_ROOT}/third_party/nlohmann-json/single_include)

# tomlplusplus (header-only TOML parser)
set(TOMLPLUSPLUS_DIR ${DOMHTTP_ROOT}/third_party/tomlplusplus)

# spdlog (header-only logging)
set(SPDLOG_DIR ${DOMHTTP_ROOT}/third_party/spdlog/include)

# Lua (for embedded scripting)
set(LUA_DIR ${DOMHTTP_ROOT}/third_party/lua)
if(NOT TARGET lualib)
    add_library(lualib STATIC
        ${LUA_DIR}/lapi.c ${LUA_DIR}/lcode.c ${LUA_DIR}/lctype.c
        ${LUA_DIR}/ldebug.c ${LUA_DIR}/ldo.c ${LUA_DIR}/ldump.c
        ${LUA_DIR}/lfunc.c ${LUA_DIR}/lgc.c ${LUA_DIR}/llex.c
        ${LUA_DIR}/lmem.c ${LUA_DIR}/lobject.c ${LUA_DIR}/lopcodes.c
        ${LUA_DIR}/lparser.c ${LUA_DIR}/lstate.c ${LUA_DIR}/lstring.c
        ${LUA_DIR}/ltable.c ${LUA_DIR}/ltm.c ${LUA_DIR}/lundump.c
        ${LUA_DIR}/lvm.c ${LUA_DIR}/lzio.c
        ${LUA_DIR}/lauxlib.c ${LUA_DIR}/lbaselib.c ${LUA_DIR}/lcorolib.c
        ${LUA_DIR}/ldblib.c ${LUA_DIR}/liolib.c ${LUA_DIR}/lmathlib.c
        ${LUA_DIR}/loadlib.c ${LUA_DIR}/loslib.c ${LUA_DIR}/lstrlib.c
        ${LUA_DIR}/ltablib.c ${LUA_DIR}/lutf8lib.c ${LUA_DIR}/linit.c
    )
    target_include_directories(lualib PUBLIC ${LUA_DIR})
    target_compile_definitions(lualib PRIVATE
        LUA_COMPAT_5_3
        LUA_USE_LINUX
    )
endif()

# fmtlib (already built at root level as fmt::fmt)
if(NOT TARGET fmt::fmt)
    add_subdirectory(${DOMHTTP_ROOT}/third_party/fmtlib ${CMAKE_BINARY_DIR}/domhttp_fmt EXCLUDE_FROM_ALL)
endif()

# --- DomHTTP core library ---

set(DOMHTTP_SOURCES
    src/request.cpp
    src/response.cpp
    src/router.cpp
    src/program.cpp
    src/runtime.cpp
    src/lua_runtime.cpp
    src/config.cpp
    src/mime.cpp
    src/template.cpp
    src/domhttp.cpp
)

add_library(domhttp_core STATIC ${DOMHTTP_SOURCES})

target_include_directories(domhttp_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${HTTPLIB_DIR}
        ${JSON_DIR}
        ${TOMLPLUSPLUS_DIR}/include
        ${SPDLOG_DIR}
        ${LUA_DIR}
)

if(DOMHTTP_RE2_INCLUDE_DIR AND DOMHTTP_RE2_LIBRARY)
    target_include_directories(domhttp_core PRIVATE ${DOMHTTP_RE2_INCLUDE_DIR})
    target_compile_definitions(domhttp_core PRIVATE DOMHTTP_HAVE_RE2)
    target_link_libraries(domhttp_core PUBLIC ${DOMHTTP_RE2_LIBRARY})
    message(STATUS "DomHTTP: RE2 routing enabled")
else()
    message(WARNING "DomHTTP: RE2 not found; using std::regex fallback")
endif()

if(DOMHTTP_ZSTD_INCLUDE_DIR AND DOMHTTP_ZSTD_LIBRARY)
    target_include_directories(domhttp_core PRIVATE ${DOMHTTP_ZSTD_INCLUDE_DIR})
    target_compile_definitions(domhttp_core PRIVATE DOMHTTP_HAVE_ZSTD)
    target_link_libraries(domhttp_core PUBLIC ${DOMHTTP_ZSTD_LIBRARY})
    message(STATUS "DomHTTP: zstd compression enabled")
else()
    message(WARNING "DomHTTP: zstd not found; transparent compression disabled")
endif()

target_compile_definitions(domhttp_core PRIVATE
    CPPHTTPLIB_OPENSSL_SUPPORT
)

target_link_libraries(domhttp_core
    PUBLIC
        lualib
        fmt::fmt
        OpenSSL::SSL
        OpenSSL::Crypto
)

# --- DomHTTP CLI executable ---

add_executable(domhttp src/main.cpp)

target_include_directories(domhttp
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${HTTPLIB_DIR}
        ${JSON_DIR}
        ${TOMLPLUSPLUS_DIR}/include
        ${SPDLOG_DIR}
        ${LUA_DIR}
)

target_compile_definitions(domhttp PRIVATE
    CPPHTTPLIB_OPENSSL_SUPPORT
)

target_link_libraries(domhttp
    domhttp_core
)

add_executable(domhttpctl src/domhttpctl.cpp)

target_include_directories(domhttpctl
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${JSON_DIR}
        ${TOMLPLUSPLUS_DIR}/include
        ${LUA_DIR}
)

target_compile_definitions(domhttpctl PRIVATE
    CPPHTTPLIB_OPENSSL_SUPPORT
)

target_link_libraries(domhttpctl
    domhttp_core
)

# --- Compiler warnings ---

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(domhttp_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(domhttp PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(domhttpctl PRIVATE -Wall -Wextra -Wpedantic)
endif()

# --- Install rules ---

include(GNUInstallDirs)

install(TARGETS domhttp
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(TARGETS domhttpctl
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(TARGETS domhttp_core lualib
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(FILES systemd/domhttp.service
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/systemd/system
)
