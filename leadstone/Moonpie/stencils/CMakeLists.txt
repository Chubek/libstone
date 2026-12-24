# Compile stencils to object files
add_library(stencils OBJECT
    custom_ops.c
    dyncall.c
    serialize.c
    ffi-library.c
    syscall.c
    process.c
)
set_target_properties(stencils PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    C_STANDARD 11
)

# Extract machine code with ELFIO at build time
add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/stencils_extracted.hpp
    COMMAND moonpie-extract-stencils $<TARGET_OBJECTS:stencils> > ${CMAKE_BINARY_DIR}/stencils_extracted.hpp
    DEPENDS stencils
)
