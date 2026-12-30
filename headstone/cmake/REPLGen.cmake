include_guard(GLOBAL)

set(LIBSTONE_AMALGAM8_EXECUTABLE "" CACHE FILEPATH
  "Prebuilt host Amalgam8 compiler with REPLGen support")

function(headstone_add_replgen target spec)
  if(NOT UNIX)
    message(FATAL_ERROR "${target} requires the POSIX REPLGen runtime")
  endif()

  get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../.." ABSOLUTE)
  set(amalgam8_dir "${root}/cornerstone/Amalgam8")
  if(LIBSTONE_AMALGAM8_EXECUTABLE)
    if(NOT EXISTS "${LIBSTONE_AMALGAM8_EXECUTABLE}")
      message(FATAL_ERROR "Host Amalgam8 not found: ${LIBSTONE_AMALGAM8_EXECUTABLE}")
    endif()
    set(generator "${LIBSTONE_AMALGAM8_EXECUTABLE}")
    set(generator_dependency "${LIBSTONE_AMALGAM8_EXECUTABLE}")
  else()
    if(CMAKE_CROSSCOMPILING)
      message(FATAL_ERROR
        "Set LIBSTONE_AMALGAM8_EXECUTABLE to a host Amalgam8 when cross-compiling")
    endif()
    if(TARGET amalgam8)
      set(generator_dependency amalgam8)
    else()
      if(NOT TARGET headstone_replgen_amalgam8)
        add_executable(headstone_replgen_amalgam8 EXCLUDE_FROM_ALL
          "${amalgam8_dir}/Amalgam8Base.cpp")
        target_compile_features(headstone_replgen_amalgam8 PRIVATE cxx_std_20)
        set_target_properties(headstone_replgen_amalgam8 PROPERTIES CXX_EXTENSIONS OFF)
        target_include_directories(headstone_replgen_amalgam8 PRIVATE
          "${root}/firestone/libdsl")
      endif()
      set(generator_dependency headstone_replgen_amalgam8)
    endif()
    set(generator "$<TARGET_FILE:${generator_dependency}>")
  endif()

  get_filename_component(spec_name "${spec}" NAME_WLE)
  set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
  set(staged_spec "${generated_dir}/${spec_name}.am8")
  set(generated_cpp "${generated_dir}/${spec_name}.cpp")
  # Amalgam8 writes beside its input. Stage the DSL in the build tree.
  configure_file("${spec}" "${staged_spec}" COPYONLY)
  add_custom_command(OUTPUT "${generated_cpp}"
    COMMAND "${generator}" --cli "${staged_spec}"
    DEPENDS "${staged_spec}" "${generator_dependency}"
    VERBATIM)

  find_package(Threads REQUIRED)
  add_executable(${target} "${generated_cpp}")
  target_compile_features(${target} PRIVATE cxx_std_20)
  target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  target_include_directories(${target} SYSTEM PRIVATE
    "${amalgam8_dir}/REPLGen/include"
    "${root}/leadstone/TTyPack/include"
    "${root}/leadstone/ZethaDB/include")
  target_link_libraries(${target} PRIVATE Threads::Threads ${CMAKE_DL_LIBS} ${ARGN})
endfunction()
