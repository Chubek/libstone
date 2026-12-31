#pragma once
#include "abi_internal.hpp"
#include <archlld/loader.hpp>
struct archlld_space {archlld::loader::AddressSpace space;};
struct archlld_plan {archlld::loader::AddressSpace::Plan plan;};
struct archlld_lease {archlld::loader::AddressSpace::Lease lease;};
