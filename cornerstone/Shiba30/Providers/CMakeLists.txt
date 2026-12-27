# The Tria and ASDL parser/schema implementations are compiled privately;
# consumers need only Shiba30's installed C++ SDK header and this library.
add_library(shiba30_providers STATIC
  Tria/tria_provider.cpp Aurocks/aurocks_provider.cpp
  NeoTMG/neotmg_provider.cpp ../Adapters/ASDL/asdl_contract.cpp
  ../Adapters/ASDL/typed_asdl.cpp
  ../../Tria/tria.c ../../ASDL/src/parser.cpp ../../ASDL/src/schema.cpp
  ../../ASDL/src/resolver.cpp)
if(SHIBA30_ENABLE_EXTERNAL_PARSERS)
  target_sources(shiba30_providers PRIVATE Process/process_provider.cpp)
else()
  target_sources(shiba30_providers PRIVATE Process/process_disabled.cpp)
endif()
target_compile_definitions(shiba30_providers PRIVATE
  SHIBA30_ENABLE_EXTERNAL_PARSERS=$<BOOL:${SHIBA30_ENABLE_EXTERNAL_PARSERS}>)
add_library(Shiba30::providers ALIAS shiba30_providers)
set_target_properties(shiba30_providers PROPERTIES EXPORT_NAME providers
  POSITION_INDEPENDENT_CODE ON)
target_compile_features(shiba30_providers PUBLIC cxx_std_20 PRIVATE c_std_99)
target_link_libraries(shiba30_providers PUBLIC Shiba30::sdk)
target_include_directories(shiba30_providers PRIVATE ../../Tria ../../ASDL/include)
install(TARGETS shiba30_providers EXPORT Shiba30Targets
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
if(SHIBA30_BUILD_TESTS)
  find_package(Perl REQUIRED)
  set(pair_c "${CMAKE_CURRENT_BINARY_DIR}/Pair.c")
  add_custom_command(OUTPUT "${pair_c}"
    COMMAND "${CMAKE_COMMAND}"
      "-DPERL=${PERL_EXECUTABLE}"
      "-DGENERATOR=${CMAKE_CURRENT_SOURCE_DIR}/../../Aurocks/scripts/aurocks.pl"
      "-DGRAMMAR=${CMAKE_CURRENT_SOURCE_DIR}/Aurocks/examples/Pair.g"
      "-DOUTPUT=${pair_c}" -P "${CMAKE_CURRENT_SOURCE_DIR}/generate_aurocks.cmake"
    DEPENDS ../../Aurocks/scripts/aurocks.pl Aurocks/examples/Pair.g generate_aurocks.cmake
    VERBATIM)
  add_executable(shiba30_provider_aurocks_fixture "${pair_c}")
  target_compile_features(shiba30_provider_aurocks_fixture PRIVATE c_std_99)
  add_executable(shiba30_frontend_providers_test ../tests/frontend_providers.cpp)
  target_link_libraries(shiba30_frontend_providers_test PRIVATE Shiba30::providers)
  target_compile_options(shiba30_frontend_providers_test PRIVATE -UNDEBUG)
  add_dependencies(shiba30_frontend_providers_test shiba30_provider_aurocks_fixture)
  add_test(NAME shiba.frontend.providers COMMAND shiba30_frontend_providers_test
    $<TARGET_FILE:shiba30_provider_aurocks_fixture>
    "${CMAKE_CURRENT_SOURCE_DIR}/../../NeoTMG/bin/neotmg"
    "${CMAKE_CURRENT_SOURCE_DIR}/NeoTMG/examples/Pair.nt"
    "${CMAKE_CURRENT_SOURCE_DIR}/NeoTMG/examples/Pair.pl")
endif()
