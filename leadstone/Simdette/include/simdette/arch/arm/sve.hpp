#pragma once
// Compatibility include. Architecture selection, native vector storage and
// portable emulation now share one implementation, avoiding divergent masks.
#include "simdette/core/batch.hpp"
#include "simdette/core/operators.hpp"
#include "simdette/arch/scalable.hpp"
