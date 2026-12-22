#pragma once
#include <quoinstone/document.hpp>
#include <postscript/math.hpp>
namespace quoinstone::document {
postscript::math::Formula math_formula(const DocumentNode&);
std::vector<postscript::math::Formula> math_formulas(const DocumentNode&);
}
