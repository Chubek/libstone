# ╔═══════════════════════════════════════════════════════════════════════════╗
# ║  Quoinstone — Native TeX and LaTeX-inspired document processing           ║
# ║                                                                          ║
# ║    .tex → [parser] → AST → [typesetter] → nodes → [output] → PDF/HTML/…  ║
# ╚═══════════════════════════════════════════════════════════════════════════╝

cmake_minimum_required(VERSION 3.15)
project(Quoinstone LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ═══════════════════════════════════════════════════════════════════
#  Third-party dependency roots
# ═══════════════════════════════════════════════════════════════════

set(THIRD_PARTY ${CMAKE_CURRENT_SOURCE_DIR}/../third_party)

find_package(Threads REQUIRED)

# --- DomCLI (command-line parsing) ---
if(NOT TARGET DomCLI)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../domlibs/domcli
                     ${CMAKE_CURRENT_BINARY_DIR}/domcli EXCLUDE_FROM_ALL)
endif()

# --- DomRL (Termscript-backed REPL input) ---
if(NOT TARGET domrl)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../domlibs/domterm
                     ${CMAKE_CURRENT_BINARY_DIR}/domterm EXCLUDE_FROM_ALL)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../domlibs/domrl
                     ${CMAKE_CURRENT_BINARY_DIR}/domrl EXCLUDE_FROM_ALL)
endif()

# --- utf8proc ---
if(NOT TARGET utf8proc)
    add_library(utf8proc STATIC ${THIRD_PARTY}/utf8proc/utf8proc.c)
    target_include_directories(utf8proc PUBLIC ${THIRD_PARTY}/utf8proc)
    set_target_properties(utf8proc PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

# FreeType's bundled gzip handles WOFF without external installed libraries.
# WOFF2 is intentionally unavailable without the optional Brotli dependency.
if(NOT TARGET freetype)
    set(FT_DISABLE_ZLIB TRUE)
    set(FT_DISABLE_BZIP2 TRUE)
    set(FT_DISABLE_PNG TRUE)
    set(FT_DISABLE_HARFBUZZ TRUE)
    set(FT_DISABLE_BROTLI TRUE)
    add_subdirectory(${THIRD_PARTY}/freetype ${CMAKE_CURRENT_BINARY_DIR}/freetype EXCLUDE_FROM_ALL)
endif()

# --- fribidi ---
if(NOT TARGET fribidi AND EXISTS ${THIRD_PARTY}/fribidi/lib/fribidi-config.h)
    add_library(fribidi STATIC
        ${THIRD_PARTY}/fribidi/lib/fribidi.c
        ${THIRD_PARTY}/fribidi/lib/fribidi-bidi.c
        ${THIRD_PARTY}/fribidi/lib/fribidi-bidi-types.c
        ${THIRD_PARTY}/fribidi/lib/fribidi-char-sets.c
        ${THIRD_PARTY}/fribidi/lib/fribidi-char-sets-utf8.c
        ${THIRD_PARTY}/fribidi/lib/fribidi-deprecated.c
        ${THIRD_PARTY}/fribidi/lib/fribidi-joining.c
        ${THIRD_PARTY}/fribidi/lib/fribidi-joining-types.c
        ${THIRD_PARTY}/fribidi/lib/fribidi-mirroring.c
        ${THIRD_PARTY}/fribidi/lib/fribidi-run.c
        ${THIRD_PARTY}/fribidi/lib/fribidi-shape.c
    )
    target_include_directories(fribidi PUBLIC ${THIRD_PARTY}/fribidi/lib)
    set_target_properties(fribidi PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()
if(NOT TARGET fribidi)
    add_library(fribidi INTERFACE)
endif()

# --- libunistring ---
if(NOT TARGET unistring AND EXISTS ${THIRD_PARTY}/libunistring/config.h)
    add_library(unistring STATIC
        ${THIRD_PARTY}/libunistring/lib/unistr/u8-mbtouc-aux.c
        ${THIRD_PARTY}/libunistring/lib/unistr/u8-mbtouc.c
        ${THIRD_PARTY}/libunistring/lib/unistr/u8-uctomb-aux.c
        ${THIRD_PARTY}/libunistring/lib/unistr/u8-uctomb.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_alnum.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_alpha.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_blank.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_cntrl.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_digit.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_graph.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_lower.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_print.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_punct.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_space.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_upper.c
        ${THIRD_PARTY}/libunistring/lib/unictype/ctype_xdigit.c
    )
    target_include_directories(unistring PUBLIC ${THIRD_PARTY}/libunistring/lib)
    set_target_properties(unistring PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()
if(NOT TARGET unistring)
    add_library(unistring INTERFACE)
endif()

# --- pugixml ---
if(NOT TARGET pugixml)
    add_library(pugixml STATIC ${THIRD_PARTY}/pugixml/src/pugixml.cpp)
    target_include_directories(pugixml PUBLIC ${THIRD_PARTY}/pugixml/src)
    set_target_properties(pugixml PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

# --- libsql ---
if(NOT TARGET libsql AND EXISTS ${THIRD_PARTY}/libsql/src/sqlite3.c)
    add_library(libsql STATIC ${THIRD_PARTY}/libsql/src/sqlite3.c)
    target_include_directories(libsql PUBLIC ${THIRD_PARTY}/libsql)
    target_compile_definitions(libsql PRIVATE SQLITE_THREADSAFE=1)
    set_target_properties(libsql PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()
if(NOT TARGET libsql)
    add_library(libsql INTERFACE)
endif()

# --- stb (header-only) ---
if(NOT TARGET stb)
    add_library(stb INTERFACE)
    target_include_directories(stb INTERFACE ${THIRD_PARTY}/stb)
endif()

# --- yaml-cpp ---
if(NOT TARGET yaml-cpp)
    add_library(yaml-cpp-static STATIC
        ${THIRD_PARTY}/yaml-cpp/src/binary.cpp
        ${THIRD_PARTY}/yaml-cpp/src/convert.cpp
        ${THIRD_PARTY}/yaml-cpp/src/directives.cpp
        ${THIRD_PARTY}/yaml-cpp/src/emit.cpp
        ${THIRD_PARTY}/yaml-cpp/src/emitfromevents.cpp
        ${THIRD_PARTY}/yaml-cpp/src/emitter.cpp
        ${THIRD_PARTY}/yaml-cpp/src/emitterstate.cpp
        ${THIRD_PARTY}/yaml-cpp/src/emitterutils.cpp
        ${THIRD_PARTY}/yaml-cpp/src/exceptions.cpp
        ${THIRD_PARTY}/yaml-cpp/src/exp.cpp
        ${THIRD_PARTY}/yaml-cpp/src/memory.cpp
        ${THIRD_PARTY}/yaml-cpp/src/node.cpp
        ${THIRD_PARTY}/yaml-cpp/src/node_data.cpp
        ${THIRD_PARTY}/yaml-cpp/src/nodebuilder.cpp
        ${THIRD_PARTY}/yaml-cpp/src/nodeevents.cpp
        ${THIRD_PARTY}/yaml-cpp/src/null.cpp
        ${THIRD_PARTY}/yaml-cpp/src/ostream_wrapper.cpp
        ${THIRD_PARTY}/yaml-cpp/src/parse.cpp
        ${THIRD_PARTY}/yaml-cpp/src/parser.cpp
        ${THIRD_PARTY}/yaml-cpp/src/regex_yaml.cpp
        ${THIRD_PARTY}/yaml-cpp/src/scanner.cpp
        ${THIRD_PARTY}/yaml-cpp/src/scanscalar.cpp
        ${THIRD_PARTY}/yaml-cpp/src/scantag.cpp
        ${THIRD_PARTY}/yaml-cpp/src/scantoken.cpp
        ${THIRD_PARTY}/yaml-cpp/src/simplekey.cpp
        ${THIRD_PARTY}/yaml-cpp/src/singledocparser.cpp
        ${THIRD_PARTY}/yaml-cpp/src/stream.cpp
        ${THIRD_PARTY}/yaml-cpp/src/tag.cpp
    )
    target_include_directories(yaml-cpp-static PUBLIC ${THIRD_PARTY}/yaml-cpp/include)
    set_target_properties(yaml-cpp-static PROPERTIES POSITION_INDEPENDENT_CODE ON)
else()
    # The top-level build provides yaml-cpp under its canonical target name.
    # Keep the local name used below available for either configuration.
    if(NOT TARGET yaml-cpp-static)
        add_library(yaml-cpp-static ALIAS yaml-cpp)
    endif()
endif()

# ═══════════════════════════════════════════════════════════════════
#  DOMTeX core library
# ═══════════════════════════════════════════════════════════════════

set(DOMTEX_CORE_SOURCES
    core/engine.cpp
    core/section_cache.cpp
    core/postscript_output.cpp
    core/parser.cpp
    core/tokenizer.cpp
    core/expander.cpp
    core/typesetter.cpp
    core/page_builder.cpp
    core/registers.cpp
    core/boxes.cpp
    core/math.cpp
    core/hyphenation.cpp
    core/hyphenation_kernel.c
    core/color.cpp
)

# lmdbxx is header-only; compile the vendored LMDB C implementation into
# domtex_core so installed static consumers do not need a separate library.
set(QUOTEX_LMDB ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/libglr/third_party/lmdb/libraries/liblmdb)
add_library(quotex_lmdb OBJECT ${QUOTEX_LMDB}/mdb.c ${QUOTEX_LMDB}/midl.c)
target_link_libraries(quotex_lmdb PRIVATE Threads::Threads)

# Changes to fragment formation or serialization invalidate persistent entries.
set(QUOTEX_FRAGMENT_ABI_INPUTS
    core/parser.cpp core/parser.h core/tokenizer.cpp core/tokenizer.h
    core/typesetter.cpp core/typesetter.h core/section_cache.cpp
    ../third_party/utf8proc/utf8proc.c ../third_party/utf8proc/utf8proc.h
    ../third_party/utf8proc/utf8proc_data.c)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${QUOTEX_FRAGMENT_ABI_INPUTS})
set(QUOTEX_FRAGMENT_ABI "")
foreach(fragment_source IN LISTS QUOTEX_FRAGMENT_ABI_INPUTS)
    file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${fragment_source}" fragment_hash)
    string(APPEND QUOTEX_FRAGMENT_ABI "${fragment_hash}")
endforeach()
string(SHA256 QUOTEX_FRAGMENT_ABI "${QUOTEX_FRAGMENT_ABI}")

# Use the in-tree interpreter and PDF encoder rather than an installed
# PostScript implementation.  The interpreter's optional Type 1 support is
# disabled by default and its compression implementation is bundled.
if(NOT TARGET Quoinstone::Postscript)
    add_subdirectory(postscript)
endif()

set(DOMTEX_FONTS_SOURCES
    fonts/font_manager.cpp
    fonts/font_loader.cpp
    fonts/font_shaper.cpp
)

set(DOMTEX_OUTPUT_SOURCES
    output/output_driver.cpp
    output/pdf_output.cpp
    output/html_output.cpp
    output/epub_output.cpp
)

set(DOMTEX_EXTENSIONS_SOURCES
    extensions/extensions.cpp
    extensions/bibliography.cpp
    extensions/index.cpp
    extensions/crossref.cpp
    extensions/gviz.cpp
)

set(DOMTEX_LATEX_SOURCES
    latex/latex_runtime.cpp
    latex/latex_package_bridge.cpp
    latex/extensions/latex_core.cpp
    latex/extensions/latex_graphics.cpp
)

set(DOMTEX_EZVIZZ_SOURCES
    ezvizz/ezvizz.cpp
)

set(DOMTEX_G3_SOURCES
    g3/g3.cpp
    g3/g3_extension.cpp
)

set(DOMTEX_PLUGINS_SOURCES
    plugins/plugin_loader.cpp
    plugins/plugin_api.cpp
)

add_library(domtex_core STATIC
    $<TARGET_OBJECTS:quotex_lmdb>
    ${DOMTEX_CORE_SOURCES}
    ${DOMTEX_FONTS_SOURCES}
    ${DOMTEX_OUTPUT_SOURCES}
    ${DOMTEX_EXTENSIONS_SOURCES}
    ${DOMTEX_LATEX_SOURCES}
    ${DOMTEX_EZVIZZ_SOURCES}
    ${DOMTEX_G3_SOURCES}
    ${DOMTEX_PLUGINS_SOURCES}
)

include(GNUInstallDirs)

target_include_directories(domtex_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/domlibs
        ${CMAKE_SOURCE_DIR}/domlibs/domdsl
        ${THIRD_PARTY}/utf8proc
        ${THIRD_PARTY}/fribidi/lib
        ${THIRD_PARTY}/libunistring/lib
        ${THIRD_PARTY}/pugixml/src
        ${THIRD_PARTY}/stb
        ${THIRD_PARTY}/yaml-cpp/include
        ${THIRD_PARTY}/tomlplusplus/include
        ${THIRD_PARTY}/nlohmann-json/include
        ${THIRD_PARTY}/libcss/include
        ${THIRD_PARTY}/libharu/include
        ${THIRD_PARTY}/libsql
        ${THIRD_PARTY}/dynalo/include
)
target_include_directories(domtex_core SYSTEM PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/lmdbxx
    ${QUOTEX_LMDB}
)

target_link_libraries(domtex_core
    PRIVATE freetype Threads::Threads
    PUBLIC
        utf8proc
        fribidi
        unistring
        pugixml
        libsql
        yaml-cpp-static
        stb
        Quoinstone::Postscript
    PRIVATE
        ${FREETYPE_LIBRARIES}
        ${HARFBUZZ_LIBRARIES}
        ${LIBHARU_LIBRARIES}
        ${LIBCSS_LIBRARIES}
        ${CMAKE_DL_LIBS}
)

target_compile_options(domtex_core PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic>
)

target_compile_definitions(domtex_core PRIVATE
    QUOTEX_FRAGMENT_ABI="${QUOTEX_FRAGMENT_ABI}"
    DOMWEAVE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    DOMLATEX_STDLIB_DIR="${CMAKE_INSTALL_FULL_DATADIR}/domtex/domlatex/stdlib"
)

# ═══════════════════════════════════════════════════════════════════
#  DOMTeX CLI executable
# ═══════════════════════════════════════════════════════════════════

set(DOMTEX_CLI_SOURCES
    cli/main.cpp
    cli/repl.cpp
    cli/cli_options.cpp
)

add_executable(domtex_cli ${DOMTEX_CLI_SOURCES})

target_include_directories(domtex_cli
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(domtex_cli
    PRIVATE
        domtex_core
        domrl
        DomCLI::DomCLI
)

target_compile_definitions(domtex_cli PRIVATE
    DOMWEAVE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

set_target_properties(domtex_cli PROPERTIES
    OUTPUT_NAME domtex
)

add_executable(domlatex_cli cli/domlatex.cpp cli/cli_options.cpp)
target_include_directories(domlatex_cli
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(domlatex_cli PRIVATE domtex_core DomCLI::DomCLI)
target_compile_definitions(domlatex_cli PRIVATE
    DOMWEAVE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(domlatex_cli PROPERTIES OUTPUT_NAME domlatex)

add_library(domtex_latex_plugin SHARED latex/plugins/latex_plugin.cpp)
target_include_directories(domtex_latex_plugin PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/plugins)
set_target_properties(domtex_latex_plugin PROPERTIES OUTPUT_NAME domtex-latex)

# ═══════════════════════════════════════════════════════════════════
#  Install
# ═══════════════════════════════════════════════════════════════════

include(GNUInstallDirs)

install(TARGETS domtex_cli
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(TARGETS domlatex_cli
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(TARGETS domtex_latex_plugin
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/domtex/plugins
)
install(TARGETS domtex_core
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

if(DOMWEAVE_BUILD_TESTS)
    foreach(frontend IN ITEMS domtex domlatex)
        add_test(NAME ${frontend}.section_cache
            COMMAND ${CMAKE_COMMAND} -DQUOIN_CLI=$<TARGET_FILE:${frontend}_cli>
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/section_cache_test.cmake)
    endforeach()
    add_executable(quointex_hyphenation_test core/hyphenation_test.cpp)
    target_link_libraries(quointex_hyphenation_test PRIVATE domtex_core)
    add_test(NAME quointex.hyphenation COMMAND quointex_hyphenation_test)
    add_executable(quointex_pattern_typesetter_test layout/test_pattern_typesetter.cpp)
    target_link_libraries(quointex_pattern_typesetter_test PRIVATE domtex_core)
    add_test(NAME quointex.pattern_typesetter COMMAND quointex_pattern_typesetter_test)
    add_executable(quointex_font_loader_test fonts/font_loader_test.cpp)
    target_compile_definitions(quointex_font_loader_test PRIVATE QUOIN_TEST_ROOT="${CMAKE_SOURCE_DIR}")
    target_link_libraries(quointex_font_loader_test PRIVATE domtex_core)
    add_test(NAME quointex.font_loader COMMAND quointex_font_loader_test)
    add_executable(quointex_html_css_test output/html_css_test.cpp)
    target_link_libraries(quointex_html_css_test PRIVATE domtex_core)
    add_test(NAME quointex.html_css COMMAND quointex_html_css_test)
    add_executable(quointex_sdk_tests sdk/tests/sdk_test.cpp)
    target_link_libraries(quointex_sdk_tests PRIVATE domtex_core)
    add_test(NAME quointex.sdk COMMAND quointex_sdk_tests)
    add_executable(quoinlatex_script_migration_test latex/script_migration_test.cpp)
    target_include_directories(quoinlatex_script_migration_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../headstone/CCAMR/include)
    target_link_libraries(quoinlatex_script_migration_test PRIVATE domtex_core)
    add_test(NAME quoinlatex.script_migration COMMAND quoinlatex_script_migration_test)
    add_executable(quointex_postscript_pipeline_test sdk/tests/postscript_pipeline_test.cpp)
    target_link_libraries(quointex_postscript_pipeline_test PRIVATE domtex_core)
    add_test(NAME quointex.postscript_pipeline COMMAND quointex_postscript_pipeline_test)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../tests/domtex-test-suite
                     ${CMAKE_BINARY_DIR}/domtex_test_build)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../tests/domlatex-test-suite
                     ${CMAKE_BINARY_DIR}/domlatex_test_build)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../tests/domlatex-package-test-suite
                     ${CMAKE_BINARY_DIR}/domlatex_package_test_build)
endif()
