# A dedicated process linked to the real Tcl 9.1 library. Never mix upstream
# Tcl_Obj/Tcl_Interp values with Xtl's native objects or load both libraries.
find_path(XTL_TCL91_INCLUDE_DIR tcl.h
    HINTS "${XTL_TCL91_ROOT}" PATH_SUFFIXES include include/tcl9.1 generic)
find_library(XTL_TCL91_LIBRARY NAMES tcl9.1 tcl91 tcl9.1t tcl91t
    HINTS "${XTL_TCL91_ROOT}" PATH_SUFFIXES lib bin unix)
find_library(XTL_TCL91_STUB_LIBRARY NAMES tclstub9.1 tclstub91 tclstub
    HINTS "${XTL_TCL91_ROOT}" PATH_SUFFIXES lib unix)
if(NOT XTL_TCL91_INCLUDE_DIR OR NOT XTL_TCL91_LIBRARY)
    message(FATAL_ERROR "Supply Tcl 9.1 headers and shared library via XTL_TCL91_ROOT or XTL_TCL91_INCLUDE_DIR/XTL_TCL91_LIBRARY")
endif()
add_executable(xtlsh-tcl91 src/compat/tcl91_main.c)
target_include_directories(xtlsh-tcl91 PRIVATE "${XTL_TCL91_INCLUDE_DIR}")
target_link_libraries(xtlsh-tcl91 PRIVATE "${XTL_TCL91_LIBRARY}")
if(MINGW)
    target_link_options(xtlsh-tcl91 PRIVATE -municode)
endif()
install(TARGETS xtlsh-tcl91 RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(BUILD_TESTING)
    if(NOT XTL_TCL91_STUB_LIBRARY)
        message(FATAL_ERROR "Testing Tcl 9.1 binary ABI requires XTL_TCL91_STUB_LIBRARY")
    endif()
    add_library(xtl91_abi_fixture MODULE tests/compat91/abi.c)
    target_compile_definitions(xtl91_abi_fixture PRIVATE USE_TCL_STUBS)
    target_include_directories(xtl91_abi_fixture PRIVATE "${XTL_TCL91_INCLUDE_DIR}")
    target_link_libraries(xtl91_abi_fixture PRIVATE "${XTL_TCL91_STUB_LIBRARY}")
    set_target_properties(xtl91_abi_fixture PROPERTIES PREFIX "")
    add_test(NAME tcl91_real_abi COMMAND xtlsh-tcl91
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/compat91/abi.tcl" $<TARGET_FILE:xtl91_abi_fixture>)
endif()
