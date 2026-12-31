#pragma once
#include <string>
#include <string_view>
#include <vector>
namespace archlld {
struct RewriteResult {std::string expression; std::vector<std::string> certificates;};
// Expressions are mathematical Int leaves or (+ x y), (- x y), (neg x),
// (* x y) when at least one operand is constant after linearization.
// A bank is (rules (rule PATTERN REPLACEMENT) ...). ?bind matches subtrees.
// Every rule must itself be an affine identity before it is eligible.
RewriteResult rewrite_expression(std::string_view expression,std::string_view rules);
bool verify_equivalence(std::string_view before,std::string_view after,std::string_view certificate);
}
