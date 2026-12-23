add_library(shiba30_sdk INTERFACE)
add_library(Shiba30::sdk ALIAS shiba30_sdk)
set_target_properties(shiba30_sdk PROPERTIES EXPORT_NAME sdk)
target_compile_features(shiba30_sdk INTERFACE cxx_std_20)
target_link_libraries(shiba30_sdk INTERFACE Shiba30::shiba30)
target_include_directories(shiba30_sdk INTERFACE
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
install(TARGETS shiba30_sdk EXPORT Shiba30Targets)
install(DIRECTORY include/shiba30 DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")

if(SHIBA30_BUILD_TESTS)
  enable_testing()
  foreach(name IN ITEMS core pipeline closure_dependence_standalone
      dominance_environ flow_externality loop_intensionality_helpers
      memory_scope_standalone typemap_standalone)
    add_executable(shiba30_sdk_${name} tests/${name}.cpp)
    target_link_libraries(shiba30_sdk_${name} PRIVATE Shiba30::sdk)
    add_test(NAME shiba.sdk.${name} COMMAND shiba30_sdk_${name})
  endforeach()
  add_executable(shiba30_sdk_send examples/send.cpp)
  target_link_libraries(shiba30_sdk_send PRIVATE Shiba30::sdk)
  add_test(NAME shiba.sdk.send COMMAND shiba30_sdk_send)
endif()
