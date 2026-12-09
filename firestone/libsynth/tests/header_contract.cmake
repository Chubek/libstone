# CTest script for the LibSynth header contract. It is invoked with cmake -P
# and checks source-tree files only; generated build files are not in scope.
cmake_minimum_required(VERSION 3.20)

if(DEFINED LIBSYNTH_SOURCE_DIR)
  get_filename_component(_source_dir "${LIBSYNTH_SOURCE_DIR}" ABSOLUTE)
else()
  get_filename_component(_source_dir "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
endif()

if(NOT EXISTS "${_source_dir}/common.hpp")
  message(FATAL_ERROR "Missing lowercase common.hpp in ${_source_dir}")
endif()
foreach(_forbidden IN ITEMS LibSynth.hpp Common.hpp NaturalSynthesis.hpp)
  if(EXISTS "${_source_dir}/${_forbidden}")
    message(FATAL_ERROR "Forbidden legacy file exists: ${_source_dir}/${_forbidden}")
  endif()
endforeach()

file(GLOB _headers "${_source_dir}/*.hpp")
file(GLOB _sources
  "${_source_dir}/tests/*.cpp" "${_source_dir}/examples/*.cpp")
list(SORT _headers)
list(SORT _sources)
if(NOT _headers)
  message(FATAL_ERROR "No LibSynth headers found in ${_source_dir}")
endif()

set(_local_names)
foreach(_header IN LISTS _headers)
  get_filename_component(_name "${_header}" NAME)
  list(APPEND _local_names "${_name}")
endforeach()

# Check the headers, the focused sources, the owning CMake file, and—when a
# repository root is supplied—the installed consumer, spellgen tool and CI
# contract. The checker itself necessarily contains the forbidden spellings,
# so it is deliberately not among the scanned files.
set(_checked ${_headers} ${_sources} "${_source_dir}/CMakeLists.txt")
if(DEFINED LIBSTONE_SOURCE_DIR)
  get_filename_component(_repo_root "${LIBSTONE_SOURCE_DIR}" ABSOLUTE)
  foreach(_extra IN ITEMS
      "${_repo_root}/firestone/tests/consumer/synth.cpp"
      "${_repo_root}/mortarstone/toolchest/spellgen-ls/CMakeLists.txt"
      "${_repo_root}/mortarstone/toolchest/spellgen-ls/README.md"
      "${_repo_root}/mortarstone/toolchest/spellgen-ls/ls.spell"
      "${_repo_root}/mortarstone/toolchest/spellgen-ls/mini-ls-backend.hpp"
      "${_repo_root}/mortarstone/toolchest/spellgen-ls/spellgen.cpp"
      "${_repo_root}/mortarstone/toolchest/spellgen-ls/header_probe.cpp"
      "${_repo_root}/mortarstone/toolchest/spellgen-ls/check_spellgen.cmake"
      "${_repo_root}/.github/workflows/libsynth.yml")
    if(EXISTS "${_extra}")
      list(APPEND _checked "${_extra}")
    endif()
  endforeach()
endif()
list(REMOVE_DUPLICATES _checked)

foreach(_file IN LISTS _checked)
  if(NOT EXISTS "${_file}")
    continue()
  endif()
  file(READ "${_file}" _content)
  string(TOLOWER "${_content}" _lower)

  # Umbrella references are rejected case-insensitively; the uppercase legacy
  # spelling of the shared header is rejected in its exact, case-sensitive form.
  string(FIND "${_lower}" "libsynth.hpp" _found)
  if(NOT _found EQUAL -1)
    message(FATAL_ERROR "Umbrella header reference in ${_file}")
  endif()
  string(FIND "${_lower}" "libsynth.h" _found)
  if(NOT _found EQUAL -1)
    message(FATAL_ERROR "Umbrella header reference in ${_file}")
  endif()
  string(FIND "${_content}" "Common.hpp" _found)
  if(NOT _found EQUAL -1)
    message(FATAL_ERROR "Uppercase legacy common header reference in ${_file}")
  endif()
  string(FIND "${_lower}" "naturalsynthesis.hpp" _found)
  if(NOT _found EQUAL -1)
    message(FATAL_ERROR "Retired natural-synthesis header reference in ${_file}")
  endif()
endforeach()

# A public LibSynth header may include standard headers, <smtlib2/...> headers
# for the explicit transport, and exactly one quoted local header: common.hpp.
# Nothing else with a .hpp spelling may be included from a header.
set(_include_pattern "#[ \t]*include[ \t]*(<[^>]+>|\"[^\"]+\")")
set(_any_include_pattern "#[ \t]*include[ \t]*[^ \t\r\n]+")
foreach(_header IN LISTS _headers)
  file(READ "${_header}" _content)
  string(REGEX MATCHALL "${_include_pattern}" _includes "${_content}")
  string(REGEX MATCHALL "${_any_include_pattern}" _all_includes "${_content}")
  list(LENGTH _includes _parsed_count)
  list(LENGTH _all_includes _declared_count)
  if(NOT _parsed_count EQUAL _declared_count)
    message(FATAL_ERROR "Unrecognized include directive in ${_header}")
  endif()

  foreach(_include IN LISTS _includes)
    if(_include MATCHES "^#[ \t]*include[ \t]*<([^>]+)>$")
      set(_path "${CMAKE_MATCH_1}")
      if(NOT (_path MATCHES "^smtlib2/" OR
              _path MATCHES "^[a-z0-9_]+([.]h)?$"))
        message(FATAL_ERROR "Non-standard angled include '${_path}' in ${_header}")
      endif()
    elseif(_include MATCHES "^#[ \t]*include[ \t]*\"([^\"]+)\"$")
      set(_path "${CMAKE_MATCH_1}")
      if(NOT _path STREQUAL "common.hpp")
        message(FATAL_ERROR "Local include '${_path}' in ${_header}; only \"common.hpp\" is allowed")
      endif()
    else()
      message(FATAL_ERROR "Unrecognized include directive '${_include}' in ${_header}")
    endif()
  endforeach()
endforeach()

# Focused tests and examples may combine individual local headers, but every
# quoted local include must name a header that actually exists in this tree.
foreach(_source IN LISTS _sources)
  file(READ "${_source}" _content)
  string(REGEX MATCHALL "${_include_pattern}" _includes "${_content}")
  foreach(_include IN LISTS _includes)
    if(_include MATCHES "^#[ \t]*include[ \t]*\"([^\"]+)\"$")
      set(_path "${CMAKE_MATCH_1}")
      if(_path MATCHES "[.]hpp$")
        get_filename_component(_name "${_path}" NAME)
        list(FIND _local_names "${_name}" _index)
        if(_index EQUAL -1)
          message(FATAL_ERROR "Unknown local include '${_path}' in ${_source}")
        endif()
      endif()
    endif()
  endforeach()
endforeach()

list(LENGTH _headers _header_count)
list(LENGTH _checked _file_count)
message(STATUS
  "LibSynth header contract passed: ${_header_count} headers, ${_file_count} files checked")
