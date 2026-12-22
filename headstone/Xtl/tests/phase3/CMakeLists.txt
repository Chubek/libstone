# Each patch contributes independently executable tests to this directory.
file(GLOB phase3_c CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/test_*.c")
foreach(source IN LISTS phase3_c)
    get_filename_component(name "${source}" NAME_WE)
    add_executable(phase3_${name} "${source}")
    target_link_libraries(phase3_${name} PRIVATE xtl)
    target_include_directories(phase3_${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../src")
    add_test(NAME phase3_${name} COMMAND phase3_${name})
endforeach()
file(GLOB phase3_tcl CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/test_*.tcl")
foreach(source IN LISTS phase3_tcl)
    get_filename_component(name "${source}" NAME_WE)
    if(name STREQUAL "test_ffi_validation" AND NOT XTL_USE_FFI)
        continue()
    endif()
    add_test(NAME phase3_${name} COMMAND $<TARGET_FILE:xtlsh> "${source}")
endforeach()

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND AND NOT CMAKE_CROSSCOMPILING AND UNIX)
    add_test(NAME phase3_aot COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/aot_test.py $<TARGET_FILE:xtl-aot> ${CMAKE_C_COMPILER})
endif()

if(Python3_Interpreter_FOUND AND UNIX AND NOT CMAKE_CROSSCOMPILING)
    add_test(NAME phase3_tcp_client COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/socket_test.py $<TARGET_FILE:xtlsh>)
endif()

add_test(NAME phase3_oo_and_generator COMMAND $<TARGET_FILE:xtlsh>
    ${CMAKE_CURRENT_SOURCE_DIR}/oo_test.tcl
    ${CMAKE_CURRENT_SOURCE_DIR}/../../library/oo-subset.tcl
    ${CMAKE_CURRENT_SOURCE_DIR}/../../library/generator.tcl)

if(XTL_USE_MILLSTONE_GRAPH)
    add_test(NAME phase3_millstone_graph COMMAND $<TARGET_FILE:xtlsh>
        ${CMAKE_CURRENT_SOURCE_DIR}/graph_test.tcl)
endif()

set(XTL_PHASE3_REFERENCE_TCLSH "" CACHE FILEPATH "Explicit Tcl 9.1 executable for strict differential tests")
if(Python3_Interpreter_FOUND AND XTL_PHASE3_REFERENCE_TCLSH AND NOT CMAKE_CROSSCOMPILING AND UNIX)
    add_test(NAME phase3_strict_differential COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/conformance.py
        --xtl $<TARGET_FILE:xtlsh> --reference ${XTL_PHASE3_REFERENCE_TCLSH}
        --report ${CMAKE_CURRENT_BINARY_DIR}/conformance.json)
endif()

if(UNIX)
    add_test(NAME phase3_project COMMAND $<TARGET_FILE:xtlsh> "${CMAKE_CURRENT_SOURCE_DIR}/project_test.tcl")
    set_tests_properties(phase3_project PROPERTIES ENVIRONMENT "XTL_LIBRARY=${CMAKE_CURRENT_SOURCE_DIR}/../../library")
endif()
