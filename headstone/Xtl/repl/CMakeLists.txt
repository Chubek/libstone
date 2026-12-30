include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/REPLGen.cmake")

headstone_add_replgen(ixtl ixtl.am8 xtl)
target_sources(ixtl PRIVATE ../tools/xtlsh_startup.c)
set_target_properties(ixtl PROPERTIES CXX_EXTENSIONS OFF)
if(XTL_USE_FFI)
    set_target_properties(ixtl PROPERTIES ENABLE_EXPORTS ON)
endif()
install(TARGETS ixtl RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BUILD_TESTING)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME ixtl_repl COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/test_ixtl.py" $<TARGET_FILE:ixtl>)
        set_tests_properties(ixtl_repl PROPERTIES TIMEOUT 20)
    endif()
endif()
