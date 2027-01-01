# Documentation build (Doxygen)
find_package(Doxygen QUIET)

set(DOCS_SOURCE_DIR  ${CMAKE_CURRENT_SOURCE_DIR})
set(DOCS_BINARY_DIR  ${CMAKE_CURRENT_BINARY_DIR})

if(DOXYGEN_FOUND)
    # Source directories to index
    set(DOXYGEN_INPUT_DIRS
        "${PROJECT_SOURCE_DIR}/include"
        "${PROJECT_SOURCE_DIR}/IR"
        "${PROJECT_SOURCE_DIR}/BE"
        "${PROJECT_SOURCE_DIR}/Passlib"
        "${PROJECT_SOURCE_DIR}/Plugins"
        "${PROJECT_SOURCE_DIR}/docs"
        "${PROJECT_SOURCE_DIR}/specs"
    )

    string(REPLACE ";" " " DOXYGEN_INPUT "${DOXYGEN_INPUT_DIRS}")
    set(DOXYGEN_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}")

    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile.in"
        "${CMAKE_CURRENT_BINARY_DIR}/Doxyfile"
        @ONLY
    )

    add_custom_target(docs
        COMMAND "${DOXYGEN_EXECUTABLE}" "${CMAKE_CURRENT_BINARY_DIR}/Doxyfile"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        COMMENT "Generating Jiterati API and manual documentation"
        VERBATIM
    )
else()
    add_custom_target(docs
        COMMAND "${CMAKE_COMMAND}" -E echo
                "Doxygen not found; install Doxygen to build documentation."
        VERBATIM
    )
endif()
