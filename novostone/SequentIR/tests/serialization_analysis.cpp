#include "sequentir/analysis.hpp"
#include "sequentir/serialization.hpp"
#include "firestone/libir/Graph.hpp"
#include <iostream>
#include <random>

namespace {
using namespace sequentir;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Call>
void reject(Call call, const char* description) {
    try { call(); }
    catch (const Error&) { return; }
    throw std::runtime_error(std::string("accepted ") + description);
}

std::string replace(std::string json, std::string_view needle, std::string_view replacement) {
    auto it = json.find(needle);
    check(it != std::string::npos, "JSON test fixture is missing field");
    json.replace(it, needle.size(), replacement);
    return json;
}

void serialization() {
    const auto p = parse(R"(sequent 1
extern external aff:u32 external_c some.pkg external_py lin:u32 aff:bool
extern flag bool flag_c pkg flag_py
func run u32
join start n:u32 cond:bool
  cut acquire n -> res:lin:u32
  cut acquire true -> optional:aff:bool
  cut call.external res optional -> ack:aff:u32
  cut release ack -> value:u32
  branch cond merge value | merge 0004294967295
join merge v:u32
  jump finish v
join finish v:u32
  return v
end
func other bool
join start
  cut call.flag -> result:bool
  return result
end
)");
    const auto encoded = serialize_json(p);
    const auto decoded = deserialize_json(encoded, encoded.size());
    check(serialize(decoded) == serialize(p), "JSON lost a Program field");
    check(serialize_json(decoded, encoded.size()) == encoded, "JSON output is not deterministic");
    check(serialize_binary(decoded) == serialize_binary(p), "JSON changed the binary payload");
    check(encoded.find("0004294967295") != std::string::npos, "numeric spelling was lost");
    check(serialize(deserialize_json(replace(encoded, "\"version\"", "\"versi\\u006fn\""))) ==
          serialize(p), "escaped object key was rejected");
    check(serialize(deserialize_json(replace(encoded, "\"external_c\"", "\"\\u0065xternal_c\""))) ==
          serialize(p), "escaped string was rejected");

    reject([&] { serialize_json(p, encoded.size() - 1); }, "one-byte overflow on write");
    reject([&] { deserialize_json(encoded, encoded.size() - 1); }, "one-byte overflow on read");
    auto full = encoded + std::string(json_document_limit - encoded.size(), ' ');
    check(serialize_json(deserialize_json(full)) == encoded, "exact input limit was rejected");
    full += ' ';
    reject([&] { deserialize_json(full, full.size()); }, "override of JSON hard ceiling");
    auto over_output = p;
    over_output.functions.back().name.assign(json_document_limit, 'x');
    reject([&] { serialize_json(over_output, json_document_limit + 1); }, "oversize JSON output");

    auto bad_input = [&](std::string_view bytes, const char* why) {
        reject([&] { deserialize_json(bytes); }, why);
    };
    bad_input("", "empty input");
    bad_input("[]", "wrong root kind");
    bad_input(encoded + "true", "trailing value");
    bad_input(encoded + std::string(1, '\0'), "embedded NUL");
    bad_input(encoded.substr(0, encoded.size() - 1), "truncated object");
    bad_input(std::string(4096, '[') + std::string(4096, ']'), "excessive nesting");
    bad_input("{\"version\":1,\"text\":\"sequent 1\\n\"}", "JSON-wrapped text");
    bad_input(replace(encoded, "\"version\":1", "\"version\":2"), "unknown version");
    bad_input(replace(encoded, "\"version\":1", "\"version\":1.0"), "noninteger version");
    bad_input(replace(encoded, "\"version\":1", "\"version\":01"), "leading zero in JSON number");
    bad_input(replace(encoded, "\"version\":1", "\"version\":1,\"version\":1"), "duplicate key");
    bad_input(replace(encoded, "\"c_symbol\":", "\"n\\u0061me\":"), "duplicate escaped key");
    bad_input(replace(encoded, "\"c_symbol\":", "\"unexpected\":"), "unknown key");
    bad_input(replace(encoded, "\"c_symbol\":\"external_c\",", ""), "missing field");
    bad_input(replace(encoded, "\"external_c\"", "false"), "wrong field type");
    bad_input(replace(encoded, "\"external_c\"", "\"bad\\u0000symbol\""), "invalid escaped identifier");
    bad_input(replace(encoded, "\"external_c\"", "\"\\ud800\""), "invalid surrogate");
    bad_input(replace(encoded, "\"external_c\"", "\"\xc0\xaf\""), "invalid UTF-8");
    bad_input(replace(encoded, "\"storage\":\"u32\"", "\"storage\":\"u8\""), "unknown storage");
    bad_input(replace(encoded, "\"usage\":\"affine\"", "\"usage\":\"unique\""), "unknown usage");
    bad_input(replace(encoded, "\"kind\":\"jump\"", "\"kind\":\"goto\""), "unknown transfer");
    bad_input(replace(encoded, "\"kind\":\"jump\",", "\"kind\":\"jump\",\"value\":\"0\","),
              "extra transfer field");
    bad_input(replace(encoded, "\"target\":\"merge\"", "\"target\":\"missing\""), "invalid continuation");
    bad_input(replace(encoded, "\"0004294967295\"", "\"4294967296\""), "overflowing operand");
    bad_input(replace(encoded, "\"op\":\"call.external\"", "\"op\":\"copy\""), "invalid cut");

    auto invalid = p;
    invalid.functions[0].joins.back().exit.no.target = "extra";
    reject([&] { serialize_json(invalid); }, "unverified Program output");
}

void control_flow() {
    auto p = parse(R"(sequent 1
func graph u32
join start cond:bool
  branch cond left | right
join left
  jump merge
join right
  jump merge
join merge
  branch true loop | done
join loop
  jump merge
join done
  branch false final | final
join final
  return 0
join unreachable
  jump right
end
func other u32
join alone
  jump alone
end
)");
    const auto flow = analyze_control_flow(p);
    check(flow.size() == 2 && flow[0].name == "graph", "functions lost or reordered");
    const auto& joins = flow[0].joins;
    check(joins[0].reachable && !joins[0].immediate_dominator, "entry has an idom");
    check(joins[0].successors == std::vector<std::size_t>{1, 2}, "branch order changed");
    check(joins[2].predecessors == std::vector<std::size_t>{0, 7}, "lost an unreachable edge");
    check(joins[2].immediate_dominator == 0, "unreachable edge affected dominance");
    check(joins[3].immediate_dominator == 0 && joins[4].immediate_dominator == 3,
          "diamond or loop idom is incorrect");
    check(joins[5].immediate_dominator == 3, "constant branch lost a structural edge");
    check(joins[5].successors == std::vector<std::size_t>{6, 6}, "lost a parallel edge");
    check(joins[6].predecessors == std::vector<std::size_t>{5, 5}, "lost a parallel predecessor");
    check(joins[6].immediate_dominator == 5, "parallel edges affected dominance");
    check(!joins[7].reachable && !joins[7].immediate_dominator, "unreachable join has an idom");
    check(flow[1].joins[0].reachable && !flow[1].joins[0].immediate_dominator,
          "self-loop entry has an idom");

    p.functions[0].joins[0].exit.yes.target = "missing";
    reject([&] { analyze_control_flow(p); }, "analysis of unverified Program");
}

void compare_firestone_dominators() {
    std::mt19937 random(17);
    for (unsigned sample = 0; sample < 200; ++sample) {
        firestone::ir::DirectedGraph<std::string> expected;
        Function f{"random", Type::parse("u32"), {}};
        const auto count = 2 + random() % 30;
        for (std::size_t i = 0; i < count; ++i) {
            std::string name = "join_" + std::to_string(i);
            expected.add_node(name);
            f.joins.push_back({std::move(name), {}, {}, {Transfer::Kind::ret, {"0"}, {}, {}}});
        }
        for (std::size_t i = 0; i < count; ++i) {
            const auto edges = random() % 3;
            if (edges == 0) continue;
            auto a = random() % count;
            expected.add_edge(i, a);
            auto& exit = f.joins[i].exit;
            exit = {Transfer::Kind::jump, {}, {f.joins[a].name, {}}, {}};
            if (edges == 2) {
                auto b = random() % count;
                expected.add_edge(i, b);
                exit = {Transfer::Kind::branch, {"false"}, {f.joins[a].name, {}}, {f.joins[b].name, {}}};
            }
        }
        const auto reachable = expected.reachable(0);
        const auto dom = firestone::ir::compute_dominators(expected, 0);
        const auto flow = analyze_control_flow({{}, {std::move(f)}});
        for (std::size_t i = 0; i < count; ++i) {
            check(flow[0].joins[i].reachable == bool(reachable.count(i)), "Firestone reachability mismatch");
            check(flow[0].joins[i].immediate_dominator == firestone::ir::immediate_dominator(i, dom),
                  "Firestone immediate dominator mismatch");
        }
    }
}
}

int main() {
    try {
        serialization();
        control_flow();
        compare_firestone_dominators();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
