#pragma once
#include "HIP.hpp"
namespace firestone::compute {
// ROCm's HIP runtime uses the same adapter contract and backend identity as HIP.
using ROCM = HIP;
} // namespace firestone::compute
