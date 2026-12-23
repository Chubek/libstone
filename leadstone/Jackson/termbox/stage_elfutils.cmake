# file(COPY) preserves symlinks; copy_directory follows recursive test links.
file(COPY "${SOURCE}/" DESTINATION "${DESTINATION}")
