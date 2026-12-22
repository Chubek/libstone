#ifndef SYNTHMX_SYNTHESIS_HPP
#define SYNTHMX_SYNTHESIS_HPP

#include "model.hpp"

#include <HoleTypes.hpp>
#include <memory>

namespace smx
{
struct Expr;
using Term = std::shared_ptr<const Expr>;

struct Expr
{
    const Operation* op;
    std::optional<Value> literal;
    std::vector<Term> args;
    std::size_t id;
    std::size_t size;
};

using libstone::firestone::synth::Outcome;
Outcome<Term> solve(const Spec& spec);
void check(const Spec& spec);
Bytes execute(const Term& term, const Input& input);
std::string expression(const Term& term, bool cpp);
std::string cpp_bytes(const Bytes& bytes);
}
#endif
