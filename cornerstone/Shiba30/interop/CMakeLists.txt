# Optional host interoperability, never a native-code generator. The shared
# wrapper keeps Tourchstone's implementation/backend dependencies private.
if(NOT TARGET Tourchstone::dynload)
  message(FATAL_ERROR "Shiba30 interoperability requires Tourchstone::dynload")
endif()
if(NOT TARGET Tourchstone::dyninvoke)
  function(shiba30_add_dyninvoke)
    set(BUILD_TESTING OFF)
    set(BUILD_SHARED_LIBS OFF)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    set(LIBSTONE_BUILD_TESTS OFF)
    set(LIBSTONE_BUILD_TOOLS OFF)
    set(DYNINVOKE_BUILD_TOOLS OFF)
    set(DYNINVOKE_BUILD_TESTS OFF)
    add_subdirectory("${shiba30_repo}/tourchstone/dyninvoke" dyninvoke EXCLUDE_FROM_ALL)
  endfunction()
  shiba30_add_dyninvoke()
endif()

add_library(shiba30_interop SHARED interop.cpp)
add_library(Shiba30::interop ALIAS shiba30_interop)
set_target_properties(shiba30_interop PROPERTIES EXPORT_NAME interop
  VERSION "${PROJECT_VERSION}" SOVERSION "${PROJECT_VERSION_MAJOR}"
  POSITION_INDEPENDENT_CODE ON CXX_EXTENSIONS OFF WINDOWS_EXPORT_ALL_SYMBOLS ON)
target_compile_features(shiba30_interop PUBLIC cxx_std_20)
target_link_libraries(shiba30_interop PUBLIC Shiba30::sdk
  PRIVATE Tourchstone::dynload Tourchstone::dyninvoke)
if(DEFINED shiba30_loader_dir)
  set_target_properties(shiba30_interop PROPERTIES INSTALL_RPATH "${shiba30_loader_dir}")
endif()
install(TARGETS shiba30_interop EXPORT Shiba30Targets
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
if(SHIBA30_BUILD_TESTS)
  add_library(shiba30_interop_fixture SHARED tests/fixture.c)
  set_target_properties(shiba30_interop_fixture PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
  target_compile_features(shiba30_interop_fixture PRIVATE c_std_11)
  target_link_libraries(shiba30_interop_fixture PRIVATE Shiba30::shiba30)
  add_executable(shiba30_interop_test tests/test.cpp)
  target_link_libraries(shiba30_interop_test PRIVATE Shiba30::interop)
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
  configure_file(tests/fixture.h "${CMAKE_CURRENT_BINARY_DIR}/fixtures/fixture.h" COPYONLY)
  add_test(NAME shiba.frontend.interop COMMAND shiba30_interop_test
    $<TARGET_FILE:shiba30_interop_fixture> "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
  set_tests_properties(shiba.frontend.interop PROPERTIES SKIP_RETURN_CODE 77)

  find_package(Perl QUIET)
  if(PERL_FOUND)
    add_test(NAME shiba.frontend.interop.dynidl COMMAND "${CMAKE_COMMAND}"
      "-DPERL=${PERL_EXECUTABLE}"
      "-DGENERATOR=${shiba30_repo}/tourchstone/dynidl/generate.pl"
      "-DINPUT=${CMAKE_CURRENT_BINARY_DIR}/fixtures/fixture.neo"
      "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/fixtures/idl"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/idl.cmake")
    set_tests_properties(shiba.frontend.interop.dynidl PROPERTIES DEPENDS shiba.frontend.interop)
  endif()
  # Validate the actual generated binding spec with the upstream pure Lua
  # constructors even when the optional QaMRpp XBind CLI is not built.
  if(EXISTS "${shiba30_repo}/third_party/lua/onelua.c" AND UNIX)
    add_executable(shiba30_interop_xbind_lua "${shiba30_repo}/third_party/lua/onelua.c")
    target_link_libraries(shiba30_interop_xbind_lua PRIVATE m)
    add_test(NAME shiba.frontend.interop.xbind-spec
      COMMAND shiba30_interop_xbind_lua "${CMAKE_CURRENT_SOURCE_DIR}/tests/xbind.lua"
      "${shiba30_repo}/tourchstone/xbind/lxbind"
      "${CMAKE_CURRENT_BINARY_DIR}/fixtures/fixture.xbind")
    set_tests_properties(shiba.frontend.interop.xbind-spec PROPERTIES DEPENDS shiba.frontend.interop)
  endif()
  if(TARGET xbind_cli)
    add_test(NAME shiba.frontend.interop.xbind COMMAND $<TARGET_FILE:xbind_cli>
      --dump-ir "${CMAKE_CURRENT_BINARY_DIR}/fixtures/fixture.xbind")
    set_tests_properties(shiba.frontend.interop.xbind PROPERTIES DEPENDS shiba.frontend.interop)
  endif()

  # Optional true foreign-language fixture; the native C ABI suite above
  # runs without installing Rust or invoking any tool outside the checkout.
  find_program(SHIBA30_RUSTC rustc)
  if(SHIBA30_RUSTC AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
      AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    set(rust_fixture "${CMAKE_CURRENT_BINARY_DIR}/libforeign_rust.so")
    add_custom_command(OUTPUT "${rust_fixture}"
      COMMAND "${SHIBA30_RUSTC}" --edition 2021 --crate-type cdylib
        "${CMAKE_CURRENT_SOURCE_DIR}/examples/foreign.rs" -o "${rust_fixture}"
      DEPENDS examples/foreign.rs VERBATIM)
    add_custom_target(shiba30_interop_rust_fixture DEPENDS "${rust_fixture}")
    add_executable(shiba30_interop_rust_test examples/use_scalar.cpp)
    target_link_libraries(shiba30_interop_rust_test PRIVATE Shiba30::interop)
    add_dependencies(shiba30_interop_rust_test shiba30_interop_rust_fixture)
    add_test(NAME shiba.frontend.interop.rust COMMAND shiba30_interop_rust_test "${rust_fixture}")
  endif()
endif()
install(DIRECTORY examples/ DESTINATION "${CMAKE_INSTALL_DATADIR}/shiba30/interop")
# The current scalar SDK uses built-in ABI layouts; install the ISA tables
# as well for direct Tourchstone ISA inspection in a relocated SDK.
if(NOT TARGET Sandstone::sandstone)
  install(FILES "${shiba30_repo}/sandstone/isa/x86.isa"
    "${shiba30_repo}/sandstone/isa/aarch64.isa"
    "${shiba30_repo}/sandstone/isa/riscv32.isa"
    "${shiba30_repo}/sandstone/isa/riscv64.isa"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/sandstone/isa")
endif()
