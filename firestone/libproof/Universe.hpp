#pragma once
#include "Core.hpp"
namespace Firestone::proof::dtt {
using Level = std::size_t;
inline constexpr Level max_universe = 64;
inline Level successor(Level level){bounded(level<max_universe,"universe level limit");return level+1;}
inline Level product_universe(Level domain,Level codomain){return std::max(domain,codomain);}
}
