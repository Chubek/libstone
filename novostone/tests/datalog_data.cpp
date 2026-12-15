#include "novostone/Datalog/Datalog.hpp"
#include <limits>

using namespace novostone::datalog;
namespace {
void check(bool value) {
  if (!value) throw std::runtime_error("Datalog data check failed");
}
template<class F> void reject(F action) {
  try { action(); } catch (const std::invalid_argument&) { return; }
  throw std::runtime_error("accepted invalid data");
}
}

int main() {
  auto m = parse(R"dl(
    .data T csv_header `name,id
"a,b",1
"say ""hi""",2`.
    .data T json `[{"name":"a,b","id":1},[3,"λ"]]`.
    .data T yaml `- id: 4
  name: foo
- [5, "bar"]`.
    .data T csv "6,last\n".
    .decl T(id: integer, name: symbol).
    .decl P(integer) derived.
    P(X) :- T(X, _), @smt("(> x0 3)", X).
  )dl");
  check(m.facts.at("T") == Relation{{1L,"a,b"},{2L,"say \"hi\""},{3L,"λ"},{4L,"foo"},{5L,"bar"},{6L,"last"}});
  check(m.program.evaluate(m.facts, "P").rows == Relation{{4L},{5L},{6L}});
  auto copy = parse(dump(m));
  check(copy.facts == m.facts && dump(copy) == dump(m));
  check(load_data(copy, "T", "csv_header", "name,id\r\n\"a\r\nb\",7\r\n") == 1);
  check(copy.facts.at("T").count({7L,"a\r\nb"}));
  check(load_data(copy, "T", "json", R"([[-9223372036854775808,"min"],[9223372036854775807,"max"]])") == 2);
  check(copy.facts.at("T").count({std::numeric_limits<std::int64_t>::max(),"max"}));
  check(load_data(copy, "T", "yaml", "- [8, foo]\n- [8, foo]") == 2);
  auto before = m.facts;
  for (auto text : {"[[7,\"ok\"],[3]]","[null]","[[1,2]]","[[1.5,\"a\"]]","[[true,\"a\"]]",
                    "[[9223372036854775808,\"big\"]]","[[]]","{}","[[[1],2]]","[",
                    R"([{"id":1,"id":2,"name":"x"}])",R"([{"id":1,"extra":"x"}])"})
    reject([&] { load_data(m, "T", "json", text); });
  for (auto text : {"- [7, ok]\n- [bad, row]", "- {id: 1, id: 2, name: x}", "- [1, null]",
                    "- &row [7, hi]\n- *row","[]\n---\n[]", "- [1, [2]]", "- {id: 3}"})
    reject([&] { load_data(m, "T", "yaml", text); });
  for (auto text : {"7,ok\n8", "a,b", "1,\"open", "1,too,many"})
    reject([&] { load_data(m, "T", "csv", text); });
  reject([&] { load_data(m, "T", "csv_header", "id,id\n1,2"); });
  reject([&] { load_data(m, "P", "json", "[]"); });
  reject([&] { load_data(m, "Missing", "csv", ""); });
  reject([&] { load_data(m, "T", "csv", "1,a\n1,a", {100,1}); });
  reject([&] { load_data(m, "T", "yaml", "[]", {1,1}); });
  reject([] { parse(".decl N(integer). .data N json `[[1],[1]]`.", "limits", {100,2}); });
  reject([] { parse(".decl N(integer). .data N json `[{\"n\":1}]`."); });
  reject([] { parse(".decl N(integer). .data N xml `<n/>`."); });
  check(before == m.facts);
}
