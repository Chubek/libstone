#pragma once
#include <quoinstone/tex.hpp>
namespace quoinstone::latex {
void install(tex::Engine&);
inline tex::Engine make_engine(){auto e=tex::make_engine();install(e);return e;}
}
