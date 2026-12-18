#pragma once
#include "ASTTransformer.hpp"
#include "ConstraintSolver.hpp"

namespace firestone::front {
inline Type specialize(const Type &t, const Substitution &bindings, const Kinds &kinds = core_kinds) {
    auto concrete = substitute(t, bindings);
    if (!kind_check(concrete, kinds) || concrete.str().find('?') != std::string::npos)
        throw std::invalid_argument("incomplete specialization");
    return concrete;
}
// Instantiate a declaration template. Recursive calls can be marked with the same template tag.
inline Node instantiate(const Node &fn, const std::vector<std::string> &params,
                        const std::vector<Type> &args) {
    if (fn.kind != "fn" || params.size() != args.size())
        throw std::invalid_argument("bad specialization");
    Substitution bindings;
    std::string suffix = "<";
    for (Id i = 0; i < params.size(); ++i) {
        if (!Type{params[i]}.variable() || !bindings.emplace(params[i], specialize(args[i], {})).second)
            throw std::invalid_argument("bad type parameter");
        if (i)
            suffix += ",";
        suffix += args[i].str();
    }
    suffix += ">";
    auto result = transform(fn, [&](Node n) {
        auto it = n.tags.find("type");
        if (it != n.tags.end() && Type{it->second}.variable())
            it->second = specialize({it->second}, bindings).str();
        if (n.kind == "call" && n.text == fn.text && n.tags.count("recursive"))
            n.text += suffix;
        return n;
    });
    result.text += suffix;
    return result;
}
} // namespace firestone::front
