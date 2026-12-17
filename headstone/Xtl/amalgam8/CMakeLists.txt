cmake_minimum_required(VERSION 3.20)
project(XtlAmalgam8 LANGUAGES CXX)

if(NOT UNIX)
  message(FATAL_ERROR "xtl-am8-pack requires POSIX atomic publication")
endif()

add_executable(xtl-am8-pack pack.cpp)
target_compile_features(xtl-am8-pack PRIVATE cxx_std_20)
target_include_directories(xtl-am8-pack SYSTEM PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}/../../../cornerstone/Amalgam8"
  "${CMAKE_CURRENT_LIST_DIR}/../../../firestone/libdsl")
set_target_properties(xtl-am8-pack PROPERTIES CXX_EXTENSIONS OFF)
