#pragma once
#include "Common.hpp"

namespace firestone::front {
struct Type {
    std::string name;
    std::vector<Type> args{};
    bool variable() const { return name.size() > 1 && name[0] == '?'; }
    bool operator==(const Type &t) const { return name == t.name && args == t.args; }
    std::string str() const {
        std::string s = name;
        if (args.empty())
            return s;
        s += "<";
        for (Id i = 0; i < args.size(); ++i) {
            if (i)
                s += ",";
            s += args[i].str();
        }
        return s + ">";
    }
};
using Kinds = std::map<std::string, Id>;
inline const Kinds core_kinds{{"Int", 0}, {"Bool", 0}, {"String", 0}, {"Unit", 0}, {"Box", 1}, {"Ref", 1}};
inline bool kind_check(const Type &t, const Kinds &kinds = core_kinds) {
    if (t.variable())
        return t.args.empty();
    auto it = kinds.find(t.name);
    if (it == kinds.end() || it->second != t.args.size())
        return false;
    for (auto &a : t.args)
        if (!kind_check(a, kinds))
            return false;
    return true;
}

// Parse the core's unary type constructors, including nested specialization results.
inline std::optional<Type> annotation(std::string text) {
    std::vector<std::string> wrappers;
    while (true) {
        auto pos = text.find('<');
        if (pos == std::string::npos)
            break;
        if (text.back() != '>' || wrappers.size() >= 128)
            return {};
        wrappers.push_back(text.substr(0, pos));
        text = text.substr(pos + 1, text.size() - pos - 2);
    }
    Type type{text};
    if (type.variable() || !kind_check(type))
        return {};
    for (auto it = wrappers.rbegin(); it != wrappers.rend(); ++it)
        type = Type{*it, {std::move(type)}};
    if (!kind_check(type))
        return {};
    return type;
}
} // namespace firestone::front
