#pragma once
#include "Front.hpp"
#include "Rewrite.hpp"
#include "VM.hpp"

namespace mull::stdlib {
inline void installFirestone(Runtime &runtime) {
  runtime.extendFirestone({{"Front", fs::frontLibrary()},
                           {"Rewrite", fs::rewriteLibrary()},
                           {"VM", fs::vmLibrary()}});
}
} // namespace mull::stdlib
