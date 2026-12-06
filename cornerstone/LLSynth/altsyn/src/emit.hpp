#ifndef SYNTHML_EMIT_HPP
#define SYNTHML_EMIT_HPP

#include <string>

namespace synthml {

struct EmitError {
    std::string file;
    int line;
    int column;
    std::string message;
};

// Translate a parsed SynthML file into LLSynth source text.
std::string emit_llsynth(void *file, const std::string &file_name);

} // namespace synthml

#endif
