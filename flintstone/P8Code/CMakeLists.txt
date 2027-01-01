cmake_minimum_required(VERSION 3.20)
project(P8Code VERSION 0.2.0 LANGUAGES C CXX)
include(GNUInstallDirs)
option(P8CODE_BUILD_TESTS "Build and register P8Code tests" ON)
set(P8CODE_DYNAMO_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../../../cornerstone/Dynamo/host/include" CACHE PATH "Dynamo include directory")
set(p8code_repository "${CMAKE_CURRENT_SOURCE_DIR}/../../..")
set(p8code_machina "${p8code_repository}/cornerstone/Machina")
add_library(p8code_machina OBJECT
    "${p8code_machina}/src/grammar.cpp"
    "${p8code_machina}/src/semantics.cpp"
    "${p8code_machina}/src/compiler.cpp"
    "${p8code_machina}/src/engine.cpp"
    "${p8code_machina}/src/jit.cpp")
target_compile_features(p8code_machina PRIVATE cxx_std_17)
target_include_directories(p8code_machina PRIVATE "${p8code_machina}/include")
set_target_properties(p8code_machina PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(p8code STATIC src/capi.cpp src/mlvm_compiler.cpp src/machina_vm.cpp
    $<TARGET_OBJECTS:p8code_machina>)
add_library(P8Code::P8Code ALIAS p8code)
target_compile_features(p8code PUBLIC cxx_std_20)
target_include_directories(p8code PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${P8CODE_DYNAMO_INCLUDE}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE "${p8code_machina}/include" "${p8code_repository}/novostone")
target_link_libraries(p8code PRIVATE ${CMAKE_DL_LIBS})
add_executable(p8code_cli src/main.cpp)
set_target_properties(p8code_cli PROPERTIES OUTPUT_NAME p8code)
target_link_libraries(p8code_cli PRIVATE p8code)
if(P8CODE_BUILD_TESTS)
  enable_testing()
  add_executable(p8code_test tests/test.cpp)
  target_link_libraries(p8code_test PRIVATE p8code)
  add_test(NAME p8code.conformance COMMAND p8code_test)
  add_executable(p8code_advanced tests/advanced.cpp)
  target_link_libraries(p8code_advanced PRIVATE p8code)
  add_test(NAME p8code.advanced COMMAND p8code_advanced ${CMAKE_CURRENT_SOURCE_DIR}/examples)
  add_executable(p8code_c_test tests/c_test.c)
  target_link_libraries(p8code_c_test PRIVATE p8code)
  set_target_properties(p8code_c_test PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  add_test(NAME p8code.c_abi COMMAND p8code_c_test)
  add_test(NAME p8code.cli COMMAND p8code_cli run ${CMAKE_CURRENT_SOURCE_DIR}/examples/arithmetic.p8a)
  set_tests_properties(p8code.cli PROPERTIES PASS_REGULAR_EXPRESSION "^42")
  add_test(NAME p8code.optimize_cli COMMAND p8code_cli optimize
    ${CMAKE_CURRENT_SOURCE_DIR}/examples/arithmetic.p8a ${CMAKE_CURRENT_BINARY_DIR}/optimized.p8)
  set_tests_properties(p8code.optimize_cli PROPERTIES FIXTURES_SETUP p8code_optimized)
  add_test(NAME p8code.run_optimized_cli COMMAND p8code_cli run ${CMAKE_CURRENT_BINARY_DIR}/optimized.p8)
  set_tests_properties(p8code.run_optimized_cli PROPERTIES
    FIXTURES_REQUIRED p8code_optimized PASS_REGULAR_EXPRESSION "^42")
endif()
install(TARGETS p8code p8code_cli EXPORT P8CodeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/p8code DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES "${P8CODE_DYNAMO_INCLUDE}/dynamo/semantic.hpp" "${P8CODE_DYNAMO_INCLUDE}/dynamo/normalize.hpp"
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/dynamo)
install(EXPORT P8CodeTargets FILE P8CodeConfig.cmake NAMESPACE P8Code:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/P8Code)
set_target_properties(p8code PROPERTIES EXPORT_NAME P8Code)
install(DIRECTORY spec/ DESTINATION ${CMAKE_INSTALL_DATADIR}/p8code/spec)
