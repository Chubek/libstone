#pragma once
#include "../../../LibDSL.hpp"
#include "../../../../libfront/ASTSerializer.hpp"

namespace mull::fs {
inline firestone::front::Node tree(const Value &value) {
  return dsl::native::detail::ast(Input{}.read(value));
}

inline Value::Object frontLibrary() {
  Value::Object lib;
  lib["Node"] = function("Front:Node", [](const Value::List &a) {
    arity(a, 3);
    if (a[0].string().empty()) throw Error("missing node kind");
    Value::List node{a[0], a[1].string()};
    node.insert(node.end(), a[2].list().begin(), a[2].list().end());
    return Value(std::move(node));
  });
  lib["Int"] = function("Front:Int", [](const Value::List &a) {
    arity(a, 1);
    auto text = Input{}.read(a[0]);
    text.quoted = false;
    auto n = dsl::native::Codec<std::int64_t>::read(text);
    return Value(Value::List{"int", std::to_string(n)});
  });
  for (const auto &[name, kind] : std::map<std::string,std::string>{
         {"Add", "add"}, {"Sub", "sub"}, {"Mul", "mul"}, {"Equal", "eq"}}) {
    lib[name] = function("Front:" + name, [kind](const Value::List &a) {
      arity(a, 2);
      return Value(Value::List{kind, "", a[0], a[1]});
    });
  }
  lib["Infer"] = function("Front:Infer", [](const Value::List &a) {
    arity(a, 1);
    auto report = firestone::front::verify(tree(a[0]));
    if (!report.ok()) throw Error(report.errors.front().message);
    return Value(report.types.at(0).str());
  });
  lib["Serialize"] = function("Front:Serialize", [](const Value::List &a) {
    arity(a, 1);
    return Value(firestone::front::serialize(tree(a[0])));
  });
  return lib;
}
} // namespace mull::fs
