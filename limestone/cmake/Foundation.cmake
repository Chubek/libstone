add_library(limestone_foundation INTERFACE)
target_compile_features(limestone_foundation INTERFACE cxx_std_20)
target_include_directories(limestone_foundation INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/..>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
