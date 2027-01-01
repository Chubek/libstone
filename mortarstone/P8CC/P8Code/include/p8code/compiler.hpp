#pragma once
#include "object.hpp"

namespace p8code {
// Compile a verified executable module to the canonical P8BC object format.
Bytes compile_object(const Module& module);
} // namespace p8code
