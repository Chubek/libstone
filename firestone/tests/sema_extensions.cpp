#include "Test.hpp"
#include <cmath>

using namespace firestone::ir;
using namespace firestone::sema;

namespace {
Instruction constant(ValueId v, std::int64_t n, Type type = Type::integer()) {
    return {Opcode::Constant, v, type, {Operand::constant(n, type)}, {}, {}, {}};
}
Instruction call(std::string name) {
    return {Opcode::Call, {}, Type::void_type(), {}, {}, {}, std::move(name)};
}
void ssa_checks() {
    ControlFlowGraph cfg;
    auto e = cfg.create_block(), a = cfg.create_block(), b = cfg.create_block(), j = cfg.create_block();
    cfg.branch(e, Operand::ref(0), a, b);
    cfg.append(a, constant(1, 5)); cfg.jump(a, j);
    cfg.append(b, constant(2, 6)); cfg.jump(b, j);
    cfg.append(j, {Opcode::Phi, ValueId{3}, Type::integer(), {Operand::ref(1), Operand::ref(2)}, {}, {a, b}, {}});
    cfg.append(j, constant(4, 17));
    cfg.return_value(j, Operand::ref(3));
    UseDefIndex index(cfg, {0});
    CHECK(index.definitions(0).front().parameter);
    CHECK(index.definitions(3).front().block == j);
    CHECK(index.uses(1).size() == 1 && index.uses(1).front().incoming == a);
    CHECK(index.uses(3).front().instruction == 2 && !index.uses(3).front().incoming);
    CHECK(index.uses(500).empty() && index.definitions(500).empty());
    CHECK(index.check_unique_definitions().empty());
    CHECK(check_phis(cfg).empty());
    CHECK(check_value_dominance(cfg, {0}).empty());
    auto unused = check_unused_values(cfg, {0});
    CHECK(unused.size() == 1 && unused[0].node == j && unused[0].instruction == 1);
    CHECK(check_unused_values(cfg, {0, 100}, {true, false}).size() == 2);

    ControlFlowGraph malformed;
    auto m = malformed.create_block(), n = malformed.create_block(), z = malformed.create_block();
    malformed.branch(m, Operand::constant(1, Type::boolean()), n, z);
    malformed.append(n, constant(3, 5)); malformed.jump(n, z);
    malformed.append(z, constant(4, 1));
    malformed.append(z, {Opcode::Phi, ValueId{5}, Type::integer(),
                         {Operand::ref(3), Operand::ref(4), Operand::ref(88)}, {}, {n, n, z}, {}});
    malformed.append(z, constant(3, 8));
    malformed.return_value(z, Operand::ref(88));
    auto phis = check_phis(malformed);
    CHECK(has_code(phis, "phi.position") && has_code(phis, "phi.duplicate"));
    CHECK(has_code(phis, "phi.predecessor") && has_code(phis, "phi.missing"));
    auto domains = check_value_dominance(malformed);
    CHECK(has_code(domains, "ssa.duplicate_definition") && has_code(domains, "ssa.undefined_use"));
    CHECK(has_code(domains, "ssa.use_dominance"));
    CHECK(UseDefIndex(malformed).definitions(3).size() == 2);

    ControlFlowGraph forward;
    auto f = forward.create_block();
    forward.append(f, {Opcode::Copy, ValueId{1}, Type::integer(), {Operand::ref(2)}, {}, {}, {}});
    forward.append(f, constant(2, 1));
    forward.return_value(f, Operand::ref(1));
    CHECK(has_code(check_value_dominance(forward), "ssa.use_dominance"));
    CHECK(has_code(check_value_dominance(forward, {2}), "ssa.duplicate_definition"));

    ControlFlowGraph loop;
    auto init = loop.create_block(), header = loop.create_block(), body = loop.create_block(), exit = loop.create_block();
    loop.append(init, constant(1, 0)); loop.jump(init, header);
    loop.append(header, {Opcode::Phi, ValueId{2}, Type::integer(), {Operand::ref(1), Operand::ref(3)}, {}, {init, body}, {}});
    loop.branch(header, Operand::ref(0), body, exit);
    loop.append(body, {Opcode::Add, ValueId{3}, Type::integer(), {Operand::ref(2), Operand::constant(1)}, {}, {}, {}});
    loop.jump(body, header);
    loop.return_value(exit, Operand::ref(2));
    CHECK(check_phis(loop).empty() && check_value_dominance(loop, {0}).empty());
    CHECK(check_return_paths(loop).empty());
    CHECK(has_code(check_return_paths(loop, {true, true}), "return.cycle"));

    ControlFlowGraph invalid;
    auto ib = invalid.create_block();
    invalid.append(ib, {Opcode::Phi, {}, Type::integer(), {Operand::ref(24)}, {}, {}, {}});
    invalid.return_value(ib);
    CHECK(has_code(check_phis(invalid), "phi.shape"));
    CHECK(has_code(check_value_dominance(invalid), "ssa.undefined_use"));
    CHECK(check_value_dominance(ControlFlowGraph{}).empty());

    ControlFlowGraph dead_values;
    auto dv = dead_values.create_block();
    dead_values.append(dv, {Opcode::Call, ValueId{0}, Type::integer(), {}, {}, {}, "side_effect"});
    dead_values.append(dv, constant(1, 0));
    dead_values.return_value(dv);
    CHECK(check_unused_values(dead_values).size() == 1);
    CHECK(check_unused_values(dead_values, {}, {false, true}).size() == 2);
    ControlFlowGraph phi_edge;
    auto pe = phi_edge.create_block(), pj = phi_edge.create_block();
    phi_edge.jump(pe, pj);
    phi_edge.append(pj, {Opcode::Phi, ValueId{1}, Type::integer(), {Operand::ref(1)}, {}, {pe}, {}});
    phi_edge.return_value(pj, Operand::ref(1));
    CHECK(check_phis(phi_edge).empty());
    CHECK(has_code(check_value_dominance(phi_edge), "ssa.use_dominance"));
}
void scalar_checks() {
    auto i8 = Type::integer(8), i16 = Type::integer(16), i32 = Type::integer(32), i64 = Type::integer(64);
    auto f32 = Type::floating(32), f64 = Type::floating(64);
    CHECK(check_literal(Operand::constant(127, i8)).empty());
    CHECK(check_literal(Operand::constant(-128, i8)).empty());
    CHECK(has_code(check_literal(Operand::constant(-129, i8)), "literal.integer_range"));
    CHECK(has_code(check_literal(Operand::constant(128, i8)), "literal.integer_range"));
    CHECK(has_code(check_literal(Operand::constant(2, Type::boolean())), "literal.boolean"));
    CHECK(has_code(check_literal(Operand::constant(1, f64)), "literal.integer_type"));
    CHECK(check_literal(Operand::constant(1, Type::integer(128))).empty());
    CHECK(has_code(check_literal(Operand::constant(1, Type::integer(128)), {false, false, false}), "literal.integer_width"));
    CHECK(has_code(check_literal(Operand::real(std::numeric_limits<double>::infinity())), "literal.nonfinite"));
    CHECK(check_literal(Operand::real(std::numeric_limits<double>::quiet_NaN()), {true, false, true}).empty());
    CHECK(has_code(check_literal(Operand::real(std::numeric_limits<double>::max(), f32)), "literal.float_range"));
    CHECK(has_code(check_literal(Operand::real(0.1, f32), {false, true, true}), "literal.float_precision"));
    CHECK(check_literal(Operand::real(0.5, f32), {false, true, true}).empty());
    CHECK(has_code(check_literal(Operand::real(1, Type::floating(16))), "literal.float_type"));
    CHECK(classify_conversion(i8, i8) == ConversionRank::Exact);
    CHECK(classify_conversion(i8, i16) == ConversionRank::Widening);
    CHECK(classify_conversion(i16, i8) == ConversionRank::ExplicitOnly);
    CHECK(classify_conversion(Type::boolean(), i8) == ConversionRank::Widening);
    CHECK(classify_conversion(i8, Type::boolean()) == ConversionRank::ExplicitOnly);
    CHECK(classify_conversion(i32, f64) == ConversionRank::Widening);
    CHECK(classify_conversion(i32, f32) == ConversionRank::ExplicitOnly);
    CHECK(classify_conversion(i64, f64) == ConversionRank::ExplicitOnly);
    CHECK(classify_conversion(f32, f64) == ConversionRank::Widening);
    CHECK(classify_conversion(f64, f32) == ConversionRank::ExplicitOnly);
    CHECK(classify_conversion(f64, i32) == ConversionRank::ExplicitOnly);
    CHECK(classify_conversion(Type::pointer("T"), Type::pointer()) == ConversionRank::ExplicitOnly);
    CHECK(classify_conversion(Type::pointer("T"), Type::pointer("U")) == ConversionRank::Incompatible);
    CHECK(classify_conversion(Type::memory(), i32) == ConversionRank::Incompatible);
    CHECK(classify_conversion(Type{}, Type{}) == ConversionRank::Incompatible);
    CHECK(has_code(check_conversion(i16, i8), "conversion.explicit_required"));
    CHECK(check_conversion(i16, i8, true).empty());
    CHECK(has_code(check_conversion(f32, Type::pointer(), true), "conversion.incompatible"));

    std::vector<OverloadCandidate> choices{{"wide", {i32, {i16}, false}}, {"exact", {i32, {i8}, false}},
                                           {"variadic", {i32, {i8}, true}}};
    auto exact = resolve_overload(choices, {i8});
    CHECK(exact.status == OverloadStatus::Unique && exact.selected == 1);
    CHECK(resolve_overload(choices, {i8, i32}).selected == 2);
    CHECK(resolve_overload(choices, {i64}).status == OverloadStatus::NoMatch);
    CHECK(resolve_overload(choices, {i8, Type{}}).status == OverloadStatus::NoMatch);
    choices = {{"L", {i32, {i8, i16}, false}}, {"R", {i32, {i16, i8}, false}}};
    auto ambiguous = resolve_overload(choices, {i8, i8});
    CHECK(ambiguous.status == OverloadStatus::Ambiguous && ambiguous.best.size() == 2 && !ambiguous.selected);
    choices.push_back({"both", {i32, {i8, i8}, false}});
    CHECK(resolve_overload(choices, {i8, i8}).selected == 2);
    choices.push_back({"same", {f32, {i8, i8}, false}});
    CHECK(resolve_overload(choices, {i8, i8}).status == OverloadStatus::Ambiguous);
    choices = {{"invalid", {Type{}, {i8}, false}}};
    CHECK(has_code(resolve_overload(choices, {i8}).diagnostics, "overload.signature"));
}
void malformed_flow() {
    ControlFlowGraph loop;
    const auto header = loop.create_block();
    loop.append(header, {Opcode::Phi, ValueId{1}, Type::integer(), {Operand::constant(9)}, {}, {header}, {}});
    loop.jump(header, header);
    CHECK(has_code(check_phis(loop), "phi.entry"));
    CHECK(has_code(check_definite_assignment(loop).diagnostics, "assignment.phi_entry"));

    ControlFlowGraph late;
    const auto entry = late.create_block(), merge = late.create_block();
    late.branch(entry, Operand::constant(1, Type::boolean()), merge, merge);
    late.append(merge, {Opcode::Copy, ValueId{2}, Type::integer(), {Operand::ref(1)}, {}, {}, {}});
    late.append(merge, {Opcode::Phi, ValueId{1}, Type::integer(), {Operand::constant(9)}, {}, {entry}, {}});
    late.return_value(merge, Operand::ref(2));
    const auto assigned = check_definite_assignment(late);
    CHECK(assigned.states.converged);
    CHECK(has_code(assigned.diagnostics, "assignment.phi_position"));
    CHECK(has_code(assigned.diagnostics, "assignment.undefined"));
    CHECK(!has_code(assigned.diagnostics, "assignment.phi"));
    CHECK(has_code(check_value_dominance(late), "ssa.use_dominance"));

    ControlFlowGraph unfinished;
    const auto block = unfinished.create_block();
    SemanticPipeline pipeline;
    pipeline.add("assignment", [](const auto& cfg) { return check_definite_assignment(cfg).diagnostics; });
    CHECK(has_code(pipeline.run(unfinished).flatten(), "terminator"));
    CHECK(!check_definite_assignment(unfinished).states.converged);
    unfinished.append(block, constant(invalid_id, 0));
    unfinished.return_value(block, Operand{});
    const auto invalid = check_definite_assignment(unfinished, {invalid_id});
    CHECK(has_code(invalid.diagnostics, "assignment.invalid_value"));
    CHECK(has_code(invalid.diagnostics, "assignment.undefined"));
    CHECK(has_code(check_returns(unfinished, Type::integer(), {}), "return.value"));
}
void policy_checks() {
    SymbolTable symbols;
    auto i32 = Type::integer(), p32 = Type::pointer("i32");
    symbols.declare(0, {"p", p32, false, 10});
    auto child = symbols.child(0);
    Symbol candidate{"p", p32, true, 11};
    CHECK(check_declaration(symbols, child, candidate).empty());
    CHECK(has_code(check_declaration(symbols, child, candidate, ShadowPolicy::Forbid), "declaration.shadow"));
    CHECK(check_declaration(symbols, child, candidate, ShadowPolicy::RequireSameType).empty());
    CHECK(has_code(check_declaration(symbols, child, {"p", i32, false, 11}, ShadowPolicy::RequireSameType), "declaration.shadow_type"));
    CHECK(has_code(check_declaration(symbols, 0, candidate), "declaration.duplicate"));
    CHECK(has_code(check_declaration(symbols, child, {"", Type{}, false, 11}), "declaration.invalid"));
    symbols.declare(child, candidate);
    Instruction store{Opcode::Store, {}, Type::void_type(), {Operand::named("p", p32), Operand::constant(1)}, {}, {}, {}};
    CHECK(has_code(check_mutability(store, symbols), "mutability.immutable"));
    CHECK(check_mutability(store, symbols, child).empty());
    MemoryAccessPolicy memory{{{"i32", i32}}, true};
    auto resolver = [&](ValueId v) { return v == 0 ? p32 : Type{}; };
    CHECK(check_memory_access(store, memory, resolver).empty());
    auto wrong = store;
    wrong.operands[1] = Operand::real(1);
    CHECK(has_code(check_memory_access(wrong, memory, resolver), "memory.pointee_type"));
    wrong.operands[0] = Operand::constant(0);
    CHECK(has_code(check_memory_access(wrong, memory, resolver), "memory.address_type"));
    wrong.operands[0] = Operand::constant(0, p32);
    CHECK(has_code(check_memory_access(wrong, memory, resolver), "memory.address_type"));
    wrong.operands.clear();
    CHECK(has_code(check_memory_access(wrong, memory, resolver), "memory.arity"));
    wrong = store; wrong.operands[0] = Operand::named("unknown", Type::pointer());
    CHECK(has_code(check_memory_access(wrong, memory, resolver), "memory.unknown_pointee"));
    CHECK(has_code(check_mutability(wrong, symbols), "mutability.undefined"));
    memory.require_known_pointee = false;
    CHECK(check_memory_access(wrong, memory, resolver).empty());
    Instruction load{Opcode::Load, ValueId{1}, i32, {Operand::ref(0)}, {}, {}, {}};
    CHECK(check_memory_access(load, memory, resolver).empty());
    load.type = Type::floating();
    CHECK(has_code(check_memory_access(load, memory, resolver), "memory.pointee_type"));

    ControlFlowGraph cfg;
    auto entry = cfg.create_block();
    cfg.append(entry, store); cfg.append(entry, constant(1, 128, Type::integer(8))); cfg.return_value(entry);
    CHECK(check_mutability(cfg, symbols, {{entry, child}}).empty());
    CHECK(check_mutability(cfg, symbols)[0].node == entry);
    CHECK(check_memory_access(cfg, memory, resolver).empty());
    CHECK(has_code(check_literals(cfg), "literal.integer_range"));
    OpcodePolicy opcodes;
    CHECK(check_opcodes(cfg, opcodes).empty());
    opcodes.allowed = std::set<Opcode>{Opcode::Store, Opcode::Constant, Opcode::Return};
    CHECK(check_opcodes(cfg, opcodes).empty());
    opcodes.forbidden.insert(Opcode::Store);
    CHECK(has_code(check_opcodes(cfg, opcodes), "opcode.forbidden"));
    opcodes.allowed = std::set<Opcode>{};
    CHECK(check_opcodes(cfg, opcodes).size() == 3);

    SemanticPipeline pipeline;
    throws<std::invalid_argument>([&] { pipeline.add("", check_phis); });
    pipeline.add("phi", check_phis);
    pipeline.add("literal", [](const auto& g) { return check_literals(g); });
    pipeline.add("opcodes", [&](const auto& g) { return check_opcodes(g, opcodes); });
    throws<std::invalid_argument>([&] { pipeline.add("phi", check_phis); });
    auto report = pipeline.run(cfg);
    CHECK(!report.ok() && report.stages.size() == 3 && report.flatten().size() == 4);
    CHECK(pipeline.run(cfg, true).stages.size() == 2);
    CHECK(SemanticPipeline{}.run(cfg).ok());
}
void interprocedural_checks() {
    CallGraph calls;
    auto a = calls.function("a"), b = calls.function("b"), c = calls.function("c");
    calls.call(a, b); calls.call(b, a); calls.call(c, c);
    CHECK(check_recursion(calls).empty());
    CHECK(check_recursion(calls, {false, true}).size() == 1);
    CHECK(check_recursion(calls, {true, false}).size() == 2);
    CHECK(check_recursion(calls, {false, false}).size() == 3);

    ControlFlowGraph fa, fb, fc, fd;
    auto ba = fa.create_block(), bb = fb.create_block(), bc = fc.create_block(), bd = fd.create_block();
    fa.append(ba, call("b")); fa.append(ba, call("anonymous")); fa.return_value(ba);
    fb.append(bb, call("a"));
    fb.append(bb, {Opcode::Store, {}, Type::void_type(),
                   {Operand::named("p", Type::pointer()), Operand::constant(1)}, {}, {}, {}});
    fb.return_value(bb);
    fc.append(bc, call("foreign")); fc.return_value(bc);
    fd.append(bd, call("pure")); fd.return_value(bd);
    FunctionBodies bodies{{"a", std::cref(fa)}, {"b", std::cref(fb)}, {"c", std::cref(fc)}, {"d", std::cref(fd)}};
    EffectSummaryMap external{{"pure", {}}, {"anonymous", {}}, {"b", {Effect::Read}}};
    auto summary = summarize_transitive_effects(bodies, external);
    CHECK(summary.at("a") == std::set<Effect>{Effect::Write});
    CHECK(summary.at("b") == std::set<Effect>{Effect::Write});
    CHECK(summary.at("c") == std::set<Effect>({Effect::Read, Effect::Write, Effect::Call}));
    CHECK(summary.at("d").empty());
    auto policy = EffectPolicy::pure(); policy.calls = external;
    auto errors = check_transitive_effects(bodies, policy);
    CHECK(has_code(errors, "effect.write") && has_code(errors, "effect.call"));
    for (const auto& d : errors) CHECK(d.message.find("d: ") != 0);

    ControlFlowGraph anonymous;
    auto unknown = anonymous.create_block();
    anonymous.append(unknown, call(""));
    anonymous.return_value(unknown);
    bodies.emplace("anonymous", std::cref(anonymous));
    policy.calls[""] = {};
    summary = summarize_transitive_effects(bodies, policy.calls);
    const std::set<Effect> conservative{Effect::Read, Effect::Write, Effect::Call};
    CHECK(summary.at("anonymous") == conservative);
    CHECK(summary.at("a") == conservative && summary.at("b") == conservative);

    ControlFlowGraph cfg;
    CHECK(has_code(check_return_paths(cfg), "return.no_entry"));
    auto entry = cfg.create_block(), dead = cfg.create_block();
    CHECK(has_code(check_return_paths(cfg, {true, false}), "return.fallthrough"));
    CHECK(has_code(check_return_paths(cfg, {true, false}), "return.none"));
    cfg.return_value(entry);
    CHECK(check_return_paths(cfg, {true, true}).empty()); // dead fallthrough is ignored
    cfg.jump(dead, dead);
    CHECK(check_return_paths(cfg, {true, true}).empty()); // dead cycle is ignored
    ControlFlowGraph self;
    auto s = self.create_block(); self.jump(s, s);
    CHECK(has_code(check_return_paths(self, {true, true}), "return.cycle"));
}
}

int main() { return test_main([] {
    ssa_checks(); scalar_checks(); malformed_flow(); policy_checks(); interprocedural_checks();
}); }
