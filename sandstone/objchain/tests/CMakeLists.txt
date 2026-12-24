find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME objchain_wrappers
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_wrappers.py")
if(TARGET objchain-objdump)
add_test(NAME objchain_objdump
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/objdump.py"
            "$<TARGET_FILE:objchain-objdump>" "${CMAKE_C_COMPILER}")
endif()
set(_oc_regression_ccamr)
if(TARGET objchain-link-ccamr)
    set(_oc_regression_ccamr "$<TARGET_FILE:objchain-link-ccamr>")
endif()
add_test(NAME objchain_regression
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/regression_integration.py"
            "$<TARGET_FILE:objchain>" "${CMAKE_C_COMPILER}" ${_oc_regression_ccamr})
add_executable(objchain_unit unit.c)
target_link_libraries(objchain_unit PRIVATE Sandstone::ObjChain)
add_test(NAME objchain_unit COMMAND objchain_unit)
add_library(objchain_api_fixture OBJECT api_fixture.c)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    # This object is linked by ObjChain as freestanding code, without a
    # sanitizer runtime. Instrument the API test itself, not its input.
    target_compile_options(objchain_api_fixture PRIVATE -fno-sanitize=all)
endif()
add_executable(objchain_api_test api.c)
target_link_libraries(objchain_api_test PRIVATE Sandstone::ObjChain)
add_test(NAME objchain_api COMMAND objchain_api_test $<TARGET_OBJECTS:objchain_api_fixture>)
if(_oc_standalone)
    set(_consumer_flags
        "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
        "-DCMAKE_C_FLAGS=${CMAKE_C_FLAGS}"
        "-DCMAKE_EXE_LINKER_FLAGS=${CMAKE_EXE_LINKER_FLAGS}")
    foreach(_config IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
        list(APPEND _consumer_flags
            "-DCMAKE_C_FLAGS_${_config}=${CMAKE_C_FLAGS_${_config}}"
            "-DCMAKE_EXE_LINKER_FLAGS_${_config}=${CMAKE_EXE_LINKER_FLAGS_${_config}}")
    endforeach()
    add_test(NAME objchain_installed_consumer
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/installed_consumer.py"
                "${CMAKE_COMMAND}" "${CMAKE_BINARY_DIR}" "$<CONFIG>"
                "${OBJCHAIN_WITH_XTL}" "${OBJCHAIN_XTL_SOURCE}"
                "$<TARGET_OBJECTS:objchain_api_fixture>" ${_consumer_flags})
endif()
foreach(_case IN ITEMS roundtrip targets partial static malformed host)
    add_test(NAME objchain_${_case}
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check.py"
                "${_case}" "$<TARGET_FILE:objchain>" "${CMAKE_C_COMPILER}")
endforeach()
if(_oc_has_dwarf)
    add_test(NAME objchain_source
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check.py"
                source "$<TARGET_FILE:objchain>" "${CMAKE_C_COMPILER}")
endif()
if(OBJCHAIN_WITH_XTL)
    add_test(NAME objchain_xtl_spec
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check.py"
                xtl "$<TARGET_FILE:objchain>" "${CMAKE_C_COMPILER}")
    add_test(NAME objchain_dwarf_annotations
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check.py"
                annotations "$<TARGET_FILE:objchain>" "${CMAKE_C_COMPILER}" "${_oc_has_dwarf}")
endif()

add_executable(objchain_sdk_test sdk.c)
target_link_libraries(objchain_sdk_test PRIVATE Sandstone::ObjChain)
add_test(NAME objchain_sdk COMMAND objchain_sdk_test)
add_test(NAME objchain_native_extensions COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/extensions.py" "$<TARGET_FILE:objchain>" "${CMAKE_C_COMPILER}")
if(TARGET objchain_driver AND TARGET objchain_lto)
    add_test(NAME objchain_plugins COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/plugins.py" "$<TARGET_FILE:objchain>"
        "${CMAKE_C_COMPILER}" "$<TARGET_FILE:objchain_driver>" "$<TARGET_FILE:objchain_lto>")
    set_tests_properties(objchain_plugins PROPERTIES SKIP_RETURN_CODE 77)
endif()
if(TARGET objchain_kernel)
    add_test(NAME objchain_kernel_link COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/kernel_link.py" "$<TARGET_FILE:objchain>"
        "${CMAKE_C_COMPILER}" "$<TARGET_FILE:objchain_kernel>")
    set_tests_properties(objchain_kernel_link PROPERTIES SKIP_RETURN_CODE 77)
endif()
