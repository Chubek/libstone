add_library(shiba30_extensions INTERFACE)
add_library(Shiba30::extensions ALIAS shiba30_extensions)
set_target_properties(shiba30_extensions PROPERTIES EXPORT_NAME extensions)
target_link_libraries(shiba30_extensions INTERFACE Shiba30::sdk)
target_compile_features(shiba30_extensions INTERFACE cxx_std_20)
target_include_directories(shiba30_extensions INTERFACE
  "$<BUILD_INTERFACE:${shiba30_repo}/firestone>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/shiba30/extension_dependencies>")
install(TARGETS shiba30_extensions EXPORT Shiba30Targets)
install(DIRECTORY "${shiba30_repo}/firestone/libmeta" "${shiba30_repo}/firestone/librewrite" "${shiba30_repo}/firestone/liblr"
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/shiba30/extension_dependencies"
  FILES_MATCHING PATTERN "*.hpp")
if(SHIBA30_BUILD_TESTS)
  add_executable(shiba30_frontend_extensions_test ../tests/frontend_extensions.cpp)
  target_link_libraries(shiba30_frontend_extensions_test PRIVATE Shiba30::extensions)
  if(MSVC)
    target_compile_options(shiba30_frontend_extensions_test PRIVATE /UNDEBUG)
  else()
    target_compile_options(shiba30_frontend_extensions_test PRIVATE -UNDEBUG)
  endif()
  add_test(NAME shiba.frontend.extensions COMMAND shiba30_frontend_extensions_test)
endif()
