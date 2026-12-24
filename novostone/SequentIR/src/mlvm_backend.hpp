#pragma once

#include "sequentir/ir.hpp"

namespace sequentir::mlvm_backend {
std::unique_ptr<Target> make_target();
std::unique_ptr<Backend> make_backend();
} // namespace sequentir::mlvm_backend
