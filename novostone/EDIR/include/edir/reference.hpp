#ifndef NOVOSTONE_EDIR_REFERENCE_HPP
#define NOVOSTONE_EDIR_REFERENCE_HPP
#include <edir/model.hpp>
namespace edir {
// Small independently specified reference profiles. They are executable
// examples and test fixtures, not claims of complete ISA conformance.
std::vector<std::string> reference_profiles();
Profile reference_profile(std::string_view name);
}
#endif
