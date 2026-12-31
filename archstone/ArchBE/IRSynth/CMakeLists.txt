# The native synthesis engine and its public SDK share ArchBE's build graph.
add_library(archbe_irsynth_sdk INTERFACE)
add_library(ArchBE::IRSynth ALIAS archbe_irsynth_sdk)
set_target_properties(archbe_irsynth_sdk PROPERTIES EXPORT_NAME IRSynth)
target_link_libraries(archbe_irsynth_sdk INTERFACE ArchBE::BESynth)
add_executable(besynth src/besynth.cpp)
target_link_libraries(besynth PRIVATE ArchBE::IRSynth)
set_target_properties(besynth PROPERTIES CXX_EXTENSIONS OFF
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/..")
