cmake_minimum_required(VERSION 3.20)
project(CephyrRuntime VERSION 1.0 LANGUAGES C CXX)
include(GNUInstallDirs)
get_filename_component(repo "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
add_library(cephyr_runtime SHARED runtime.cpp millstone.c)
add_library(Cephyr::Runtime ALIAS cephyr_runtime)
set_target_properties(cephyr_runtime PROPERTIES EXPORT_NAME Runtime SOVERSION 1
  C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_compile_features(cephyr_runtime PRIVATE c_std_11 cxx_std_20)
target_include_directories(cephyr_runtime PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
  PRIVATE "${repo}/millstone/kernels" "${repo}/headstone/CCAMR/include")
target_link_libraries(cephyr_runtime PRIVATE ${CMAKE_DL_LIBS})
install(TARGETS cephyr_runtime EXPORT CephyrTargets LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES ../include/cephyr/CephyrRuntime.h DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cephyr")
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  install(EXPORT CephyrTargets NAMESPACE Cephyr:: FILE CephyrRuntimeConfig.cmake
          DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/CephyrRuntime")
endif()
