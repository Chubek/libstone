find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(objchain_unit unit.c)
target_link_libraries(objchain_unit PRIVATE Sandstone::ObjChain)
add_test(NAME objchain_unit COMMAND objchain_unit)
foreach(_case IN ITEMS roundtrip partial static malformed host)
    add_test(NAME objchain_${_case}
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check.py"
                "${_case}" "$<TARGET_FILE:objchain>" "${CMAKE_C_COMPILER}")
endforeach()
if(OBJCHAIN_WITH_XTL)
    add_test(NAME objchain_xtl_spec
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check.py"
                xtl "$<TARGET_FILE:objchain>" "${CMAKE_C_COMPILER}")
endif()
