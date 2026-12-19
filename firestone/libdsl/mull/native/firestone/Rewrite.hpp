#pragma once
#include "../../../LibDSL.hpp"
#include "../../../../librewrite/Rewrite.hpp"

namespace mull::fs {
inline Value::Object rewriteLibrary() {
  Value::Object lib;
  lib["Term"] = function("Rewrite:Term", [](const Value::List &a) {
    arity(a, 2);
    if (a[0].string().empty()) throw Error("missing operator");
    if (a[1].list().empty()) return a[0];
    Value::List term{a[0]};
    term.insert(term.end(), a[1].list().begin(), a[1].list().end());
    return Value(std::move(term));
  });
  lib["Apply"] = function("Rewrite:Apply", [](const Value::List &a) {
    arity(a, 3);
    namespace rw = firestone::rewrite;
    using Codec = dsl::native::Codec<rw::Term>;
    Input input;
    auto term = Codec::read(input.read(a[0]));
    auto lhs = Codec::read(input.read(a[1]));
    auto rhs = Codec::read(input.read(a[2]));
    rw::validate_rule(lhs, rhs);
    auto match = rw::match(lhs, term);
    if (!match) return Value{};
    // Bound repeated captures before materializing the replacement.
    std::size_t remaining = 1024 * 1024;
    auto charge = [&](auto &self, const rw::Term &n, bool pattern) -> void {
      if (pattern && rw::is_variable(n)) return self(self, match->at(n.op), false);
      if (n.op.size() >= remaining) throw Error("replacement limit exceeded");
      remaining -= n.op.size() + 1;
      for (const auto &child : n.children) self(self, child, pattern);
    };
    charge(charge, rhs, true);
    return output(Codec::write(rw::substitute(rhs, *match)));
  });
  return lib;
}
} // namespace mull::fs
