#include "Test.hpp"
#include <chrono>
#include <limits>

using namespace firestone;

namespace {
void runtime_operations() {
    CHECK(bignum::lcm(-12, 18) == 36);
    CHECK(bignum::lcm(0, 0).is_zero());
    const auto big = bignum::BigInt(1) << 100;
    CHECK(bignum::lcm(big, 6) == big * 3);

    compute::NDRange range{{12, 8, 1}, {3, 4, 1}};
    CHECK(range.work_groups({}) == std::array<std::size_t, 3>{4, 2, 1});
    range.local[0] = 0;
    throws<std::invalid_argument>([&] { range.work_groups({}); });

    concurrency::Channel<int> channel(1);
    const auto poll = std::chrono::milliseconds(0);
    CHECK(!channel.receive_for(poll));
    CHECK(channel.send(42));
    channel.close();
    CHECK(channel.receive_for(poll) == 42);
    CHECK(!channel.receive_for(poll));

    std::byte pixels[16]{};
    gfx::Frame frame{pixels, sizeof pixels, {1, 2}, 8};
    CHECK(frame.row(1) == pixels + 8);
    throws<std::out_of_range>([&] { frame.row(2); });
    --frame.bytes;
    throws<std::invalid_argument>([&] { frame.row(0); });

    intrin::Mask<3> a, b;
    a[1] = b[1] = true;
    CHECK((a ^ b).none());
    a[0] = true;
    CHECK((a ^ b).count() == 1);

    memory::Buffer bytes;
    bytes.append("abc", 3);
    bytes.append(bytes.data(), 3);
    bytes.reserve(12);
    auto storage = bytes.data();
    bytes.append(storage + 1, 2);
    CHECK(storage == bytes.data() && std::memcmp(storage, "abcabcbc", 8) == 0);
    bytes.erase(1, 3);
    CHECK(bytes.size() == 5 && std::memcmp(storage, "abcbc", 5) == 0);
    throws<std::out_of_range>([&] { bytes.erase(1, std::numeric_limits<std::size_t>::max()); });
    bytes.erase(5, 0);

    vm::CallStack stack;
    vm::CallFrame call;
    call.pc = 7;
    stack.push(call);
    call.pc = 9;
    stack.push(call);
    throws<vm::VMError>([&] { stack.unwind_to(3); });
    CHECK(stack.size() == 2);
    stack.unwind_to(1);
    CHECK(stack.top().pc == 7);
    stack.unwind_to(0);
    CHECK(stack.size() == 0);
}

void compiler_queries() {
    const auto integer = ir::Type::integer();
    ir::CPSGraph continuations;
    auto first = continuations.continuation("first", {integer});
    auto second = continuations.continuation("second", {integer});
    auto third = continuations.continuation("third", {ir::Type::boolean()});
    CHECK(cps::same_signature(continuations, first, second));
    CHECK(!cps::same_signature(continuations, first, third));

    ir::ControlFlowGraph cfg;
    auto entry = cfg.create_block();
    auto exit = cfg.create_block();
    cfg.jump(entry, exit);
    CHECK(cfg.exit_blocks() == std::vector<ir::BlockId>{exit});

    isel::Graph dag;
    auto x = dag.add("x");
    dag.add("add", {x, x});
    CHECK(dag.use_counts() == std::vector<std::size_t>{2, 0});

    isched::Graph graph;
    isched::Operation op;
    op.opcode = "add";
    for (int i = 0; i < 3; ++i) graph.add(op);
    graph.depend(0, 1, 3);
    graph.depend(1, 2, 4);
    graph.depend(0, 2, 5);
    graph.depend(2, 0, 1, isched::DependencyKind::Data, 1);
    CHECK(graph.earliest_starts() == std::vector<isched::Cycle>{0, 3, 7});
    graph.depend(1, 2, std::numeric_limits<isched::Cycle>::max());
    throws<std::overflow_error>([&] { graph.earliest_starts(); });

    CHECK(!regalloc::overlaps(regalloc::LiveRange{2, 2}, {1, 3}));
    CHECK(!regalloc::intersection({1, 3}, {3, 4}));
    auto common = regalloc::intersection({1, 4}, {2, 5});
    CHECK(common && common->begin == 2 && common->end == 4);

    object::ClassHierarchy classes;
    CHECK(!classes.find_class("Base"));
    auto base = classes.create("Base");
    CHECK(classes.find_class("Base") == base);
    sema::SymbolTable symbols;
    auto child = symbols.child(symbols.root());
    CHECK(!symbols.declaring_scope(child, "x"));
    symbols.declare(0, {"x", integer});
    CHECK(symbols.declaring_scope(child, "x") == 0);
    symbols.declare(child, {"x", integer});
    CHECK(symbols.declaring_scope(child, "x") == child);

    type::Layout layout{8, 8, {}};
    CHECK(layout.array_size(3) == 24);
    throws<std::overflow_error>([&] { layout.array_size(std::numeric_limits<std::size_t>::max()); });
}

void syntax_and_rewriting() {
    front::Span span{"a", 1, 4};
    CHECK(span.contains(1) && !span.contains(4));
    CHECK(span.overlaps({"a", 3, 5}) && !span.overlaps({"a", 2, 2}));
    CHECK(!span.overlaps({"b", 1, 4}));

    auto table = lr::generateLRTable(lr::readEBNF("S = 'x' | 'y';"));
    auto expected = table.expectedTerminals(0);
    CHECK(expected.size() == 2 && expected[0] < expected[1]);
    throws<std::out_of_range>([&] { table.expectedTerminals(table.stateCount()); });

    meta::ExpansionManager macros;
    macros.define("x", meta::ObjectMacro(meta::lift(1)));
    macros.define("x", meta::ObjectMacro(meta::lift(2)), 1);
    CHECK(macros.clear_stage() == 1 && macros.clear_stage() == 0);
    CHECK(!macros.contains("x") && macros.contains("x", 1));

    rewrite::Term term{"f", {{"x"}}};
    CHECK(term.subterm({0}).op == "x");
    throws<std::out_of_range>([&] { term.subterm({1}); });
    eqsat::EGraph graph;
    auto root = graph.add(term);
    auto version = graph.version();
    CHECK(!graph.lookup_term({"f", {{"y"}}}));
    CHECK(graph.version() == version);
    auto x = graph.add(rewrite::Term{"x"});
    auto y = graph.add(rewrite::Term{"y"});
    graph.merge(x, y);
    CHECK(graph.lookup_term({"f", {{"y"}}}) == root);

    trs::StringRewriter rules;
    rules.add_rule({"identity", "x", "x"});
    rules.add_rule({"reduce", "xx", "x"});
    CHECK(!rules.is_normal_form("xxx"));
    CHECK(rules.is_normal_form(rules.run("xxx").value));
}
} // namespace

int main() {
    return test_main([] {
        runtime_operations();
        compiler_queries();
        syntax_and_rewriting();
    });
}
