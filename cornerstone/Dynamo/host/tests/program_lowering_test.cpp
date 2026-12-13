// ===========================================================================
// W10 — executable WHOLE-PROGRAM cross-IR lowering test.
//
// Forge(graph/SSA) -> Mirth(linear three-address) -> StackVM(slot stack
// machine) over a CONCRETE program of typed operation applications, with
// per-hop signature/type/effect validation, operand rewriting, data-flow and
// stack-correspondence checks, and BOUNDED concrete correspondence evidence
// obtained by executing source and lowered programs under dynamo::sem::eval.
//
// Build (standalone, per the corrective brief):
//   cd $DYN
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/program_lowering_test.cpp -o /tmp/program_lowering_test
//   /tmp/program_lowering_test [EXAMPLES_DIR]
// (join the two documented commands on one line to run; EXAMPLES_DIR defaults
//  to "examples" or $DYNAMO_EXAMPLES_DIR)
//
// Sanitizers (also exercised by the owner):
//   g++ -std=c++20 -O1 -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer -I host/include host/tests/program_lowering_test.cpp -o /tmp/program_lowering_test_asan
//
// WHAT THIS TEST ESTABLISHES, AND WHAT IT DOES NOT
//   * Certified hops come from the structural + per-operation obligation set in
//     program_lowering.hpp (certificates are re-derivable).
//   * Bounded execution of 8 deterministic inputs is EVIDENCE ONLY. It is
//     printed sample by sample and never turned into an equivalence proof.
//   * Every unsupported case is EXPECTED TO BE REFUSED with an explicit
//     diagnostic; nothing is approximated.
//   * NO native/binary decoding is performed or claimed.
// ===========================================================================
#include <dynamo/semantic.hpp>
#include <dynamo/lowering.hpp>
#include <dynamo/program_lowering.hpp>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace dynamo::sem;
using namespace dynamo::sem::proglower;

static int PASS = 0;
static int FAIL = 0;

static void ck(bool cond, const std::string &msg) {
    if (cond) {
        ++PASS;
        std::cout << "[PASS] " << msg << "\n";
    } else {
        ++FAIL;
        std::cout << "[FAIL] " << msg << "\n";
    }
}

static std::string slurp(const std::string &p) {
    std::ifstream f(p);
    if (!f) throw std::runtime_error("cannot read: " + p);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

static std::string hexv(std::uint64_t v) {
    char b[32];
    std::snprintf(b, sizeof b, "0x%08llx", static_cast<unsigned long long>(v));
    return std::string(b);
}

// --- pretty printers (deterministic, bounded) --------------------------------
static void print_program(const Program &p, const SemanticModel &m,
                          const std::string &label) {
    std::cout << "  " << label << " [IR " << p.ir << ", representation "
              << p.representation << "]\n";
    std::cout << "    parameters:";
    for (const auto &pa : p.parameters)
        std::cout << " " << pa.name << ":" << pa.type.to_string();
    std::cout << "\n";
    for (std::size_t i = 0; i < p.instructions.size(); ++i) {
        const OpApplication &a = p.instructions[i];
        const OperationDecl *d = m.find(a.op);
        std::cout << "    #" << i << "  " << (a.result.empty() ? "-" : a.result)
                  << " = " << a.op << "(";
        for (std::size_t j = 0; j < a.operands.size(); ++j) {
            if (j) std::cout << ", ";
            if (d && j < d->operands.size()) std::cout << d->operands[j].name << "=";
            if (a.operands[j].kind == OperandKind::Immediate)
                std::cout << "imm " << hexv(a.operands[j].bits) << ":"
                          << a.operands[j].type.to_string();
            else
                std::cout << a.operands[j].value;
        }
        std::cout << ")";
        if (!a.result.empty()) std::cout << " : " << a.result_type.to_string();
        std::cout << "\n";
    }
    std::cout << "    returns:";
    for (const auto &r : p.returns) std::cout << " " << r;
    std::cout << "\n";
}

static void print_stack(const StackProgram &sp, const SemanticModel &m) {
    std::cout << "  stack program [IR " << sp.ir << ", from " << sp.source_ir
              << ", " << sp.slot_count << " slots]\n";
    for (const auto &b : sp.parameters)
        std::cout << "    slot" << b.slot << " = parameter " << b.value << ":"
                  << b.type.to_string() << "\n";
    std::size_t height = 0;
    for (std::size_t i = 0; i < sp.instructions.size(); ++i) {
        const StackInstr &in = sp.instructions[i];
        std::cout << "    " << i << ": ";
        if (in.kind == StackInstrKind::PushSlot) {
            std::cout << "push.slot " << in.slot;
            ++height;
        } else if (in.kind == StackInstrKind::StoreSlot) {
            std::cout << "store.slot " << in.slot;
            --height;
        } else {
            const OperationDecl *d = m.find(in.op);
            std::cout << "apply " << in.op << "(";
            for (std::size_t j = 0; j < in.args.size(); ++j) {
                if (j) std::cout << ", ";
                if (d && j < d->operands.size()) std::cout << d->operands[j].name << "=";
                if (in.args[j].from_stack) std::cout << "pop";
                else std::cout << "imm " << hexv(in.args[j].bits);
            }
            std::cout << ")";
            std::size_t pops = 0;
            for (const auto &a : in.args)
                if (a.from_stack) ++pops;
            height -= pops;
            if (d) height += d->results.size();
        }
        std::cout << "   // height " << height << "\n";
    }
    std::cout << "    returns:";
    for (const auto &b : sp.returns)
        std::cout << " slot" << b.slot << "(" << b.value << ")";
    std::cout << "\n";
}

// --- the concrete Forge program ---------------------------------------------
// Deliberately NOT in dependency order: instruction #0 consumes values defined
// by #1 and #3, and the effectful store (#2) precedes the effectful load (#6)
// in source order, so the linearisation is a real whole-program obligation.
static Program build_forge_program() {
    Program p;
    p.ir = "forge";
    p.representation = "graph";
    p.parameters = {Parameter{"a", t_int(32)}, Parameter{"b", t_int(32)},
                    Parameter{"c", t_int(32)}};
    // 0: t3 = xor(t2, t1)
    p.instructions.push_back(app("xor", {value_operand("t2"), value_operand("t1")},
                                 "t3", t_int(32)));
    // 1: t1 = mul(a, b)
    p.instructions.push_back(app("mul", {value_operand("a"), value_operand("b")},
                                 "t1", t_int(32)));
    // 2: store(k, t4)      [effectful]
    p.instructions.push_back(app("store", {value_operand("k"), value_operand("t4")},
                                 "", Type{}));
    // 3: t2 = add(t1, c)
    p.instructions.push_back(app("add", {value_operand("t1"), value_operand("c")},
                                 "t2", t_int(32)));
    // 4: k = const(imm 4)
    p.instructions.push_back(app("const", {immediate_operand(4, 32u)}, "k",
                                 t_int(32)));
    // 5: t4 = neg(t3)
    p.instructions.push_back(app("neg", {value_operand("t3")}, "t4", t_int(32)));
    // 6: t5 = load(k)      [effectful]
    p.instructions.push_back(app("load", {value_operand("k")}, "t5", t_int(32)));
    // 7: r = sub(t5, t2)
    p.instructions.push_back(app("sub", {value_operand("t5"), value_operand("t2")},
                                 "r", t_int(32)));
    // 8: q = eq(r, t2)     (unused result: dead values must not break stackification)
    p.instructions.push_back(app("eq", {value_operand("r"), value_operand("t2")},
                                 "q", t_int(32)));
    p.returns = {"r"};
    return p;
}

static std::vector<ProgramInputs> evidence_inputs() {
    std::vector<ProgramInputs> in;
    auto add = [&](std::uint64_t a, std::uint64_t b, std::uint64_t c,
                   std::map<std::uint64_t, std::uint64_t> mem) {
        ProgramInputs s;
        s.parameters = {Value{a & 0xFFFFFFFFu, 32}, Value{b & 0xFFFFFFFFu, 32},
                        Value{c & 0xFFFFFFFFu, 32}};
        s.memory = std::move(mem);
        in.push_back(std::move(s));
    };
    add(7, 5, 3, {{4, 0x11111111u}});
    add(0, 0, 0, {});
    add(0xFFFFFFFFu, 0xFFFFFFFFu, 1, {});
    add(0x80000000u, 2, 0x7FFFFFFFu, {{4, 0xDEADBEEFu}});
    add(1, 0, 0xFFFFFFFFu, {});
    add(123456789u, 987654321u, 0xDEADBEEFu, {});
    add(0x10000u, 0x10000u, 0xFFFFu, {{0, 1}, {4, 2}});
    add(0xFFFFu, 0x1u, 0x80000000u, {});
    return in;
}

static void report_evidence(const CorrespondenceEvidence &ev,
                            const std::string &label) {
    std::cout << "  " << label << ": " << ev.summary() << "\n";
    for (std::size_t i = 0; i < ev.samples.size(); ++i) {
        const CorrespondenceSample &s = ev.samples[i];
        std::cout << "    sample " << i << " inputs(";
        for (std::size_t j = 0; j < s.inputs.parameters.size(); ++j)
            std::cout << (j ? "," : "")
                      << hexv(s.inputs.parameters[j].bits);
        std::cout << ") mem0" << memory_text(s.inputs.memory) << "\n";
        std::cout << "      source: ok=" << (s.source.ok ? "true" : "false")
                  << " trapped=" << (s.source.trapped ? "true" : "false")
                  << " result=";
        for (std::size_t j = 0; j < s.source.results.size(); ++j)
            std::cout << (j ? "," : "") << value_text(s.source.results[j]);
        std::cout << " mem" << memory_text(s.source.memory) << " trace="
                  << trace_text(s.source.trace) << "\n";
        std::cout << "      target: ok=" << (s.target.ok ? "true" : "false")
                  << " trapped=" << (s.target.trapped ? "true" : "false")
                  << " result=";
        for (std::size_t j = 0; j < s.target.results.size(); ++j)
            std::cout << (j ? "," : "") << value_text(s.target.results[j]);
        std::cout << " mem" << memory_text(s.target.memory) << " trace="
                  << trace_text(s.target.trace) << "\n";
        std::cout << "      equivalent=" << (s.equivalent ? "true" : "false");
        if (!s.equivalent) std::cout << " mismatch='" << s.mismatch << "'";
        std::cout << "\n";
    }
}

int main(int argc, char **argv) {
    try {
#ifndef DYNAMO_EXAMPLES_DIR
#define DYNAMO_EXAMPLES_DIR ""
#endif
        // Resolution order: explicit argv[1], the build-time examples root
        // baked in by CMake, $DYNAMO_EXAMPLES_DIR, then the source-relative
        // default. This keeps the standalone and CTest invocations identical.
        const std::string baked = DYNAMO_EXAMPLES_DIR;
        const std::string ex =
            (argc > 1) ? argv[1]
                       : (!baked.empty()
                              ? baked
                              : (std::getenv("DYNAMO_EXAMPLES_DIR")
                                     ? std::string(std::getenv("DYNAMO_EXAMPLES_DIR"))
                                     : std::string("examples")));
        const Budget budget;

        std::cout << "=== W10 whole-program lowering "
                     "(Forge graph -> Mirth linear -> StackVM stack) ===\n";
        std::cout << scope_statement() << "\n";

        // ------------------------------------------------------------------
        // 1. Load the three declarations and the two typed contracts.
        // ------------------------------------------------------------------
        SemanticModel forge = SemanticModel::from_json(
            slurp(ex + "/10-forge-ir/forge.sem.json"));
        SemanticModel mirth = SemanticModel::from_json(
            slurp(ex + "/12-forge-lowering/mirth.sem.json"));
        SemanticModel stackvm = SemanticModel::from_json(
            slurp(ex + "/12-forge-lowering/stackvm.sem.json"));
        const std::string gc_text =
            slurp(ex + "/12-forge-lowering/contracts/lowering.graph.json");
        const std::string lc_text =
            slurp(ex + "/12-forge-lowering/contracts/lowering.linear.json");
        ProgramLoweringContract gc = parse_program_contract(gc_text);
        ProgramLoweringContract lc = parse_program_contract(lc_text);
        // Level-1 (operation-level) API takes the a09 contract type directly.
        const a09::LoweringContract gc_op = a09::parse_contract(gc_text);
        const a09::LoweringContract lc_op = a09::parse_contract(lc_text);
        const std::string stack_effects_json =
            slurp(ex + "/12-forge-lowering/contracts/stack_effects.json");

        std::cout << "\n-- declarations / contracts --\n";
        ck(forge.name() == "forge" && mirth.name() == "mirth" &&
               stackvm.name() == "stackvm",
           "loaded forge/mirth/stackvm declarations from examples (including "
           "example 12 contracts)");
        ck(gc.source == "forge" && gc.target == "mirth" && gc.mapping.size() == 34,
           "graph contract binds forge -> mirth with 34 operation mappings");
        ck(lc.source == "mirth" && lc.target == "stackvm" && lc.mapping.size() == 22,
           "linear contract binds mirth -> stackvm with 22 operation mappings");
        ck(parse_program_contract("{\"protocol\":\"bogus\"}").mapping.empty(),
           "parse_program_contract conservatively rejects an unknown protocol");

        // ------------------------------------------------------------------
        // 2. Operation-level correspondence (a09) — the OTHER level.
        // ------------------------------------------------------------------
        std::cout << "\n-- LEVEL 1: operation correspondence (a09) --\n";
        a09::LoweringOutcome op_out = a09::verify_lowering(forge, mirth, gc_op, budget);
        ck(op_out.ok && is_proof_grade(op_out.verdict),
           "a09::verify_lowering(forge->mirth) is proof-grade at the OPERATION "
           "level (34 pairs)");
        ck(op_out.certificates.size() == 34, "operation level produced 34 certificates");
        bool op_all_recheck = true;
        for (const auto &c : op_out.certificates)
            op_all_recheck &= a09::recheck_certificate(c);
        ck(op_all_recheck, "every operation-level certificate re-derives independently");

        a09::LiftOutcome lift_gm = a09::lift(forge, mirth, gc_op, budget);
        a09::LiftOutcome lift_ms = a09::lift(mirth, stackvm, lc_op, budget);
        ck(lift_gm.ok && is_proof_grade(lift_gm.verdict),
           "a09::lift(forge<->mirth) EXECUTES and is proof-grade in both directions");
        ck(lift_ms.ok && is_proof_grade(lift_ms.verdict),
           "a09::lift(mirth<->stackvm) EXECUTES and is proof-grade in both directions");
        bool lift_subjects = !lift_gm.certificates.empty();
        bool saw_lowering = false, saw_lifting = false;
        for (const auto &c : lift_gm.certificates) {
            if (c.subject.rfind("lowering:", 0) == 0) saw_lowering = true;
            if (c.subject.rfind("lifting:", 0) == 0) saw_lifting = true;
        }
        ck(lift_subjects && saw_lowering && saw_lifting,
           "round-trip certificates carry explicit lowering:/lifting: directions");
        ck(op_out.certificates[0].kind == "lowering",
           "operation-level certificate kind is 'lowering' (distinct from "
           "whole-program 'program_lowering')");
        std::cout << "  NOTE: operation correspondence proves single operations. It\n"
                     "        says nothing about instruction order, data flow or the\n"
                     "        stack; those are this module's whole-program obligations.\n";

        // ------------------------------------------------------------------
        // 3. The concrete program and its source-level validation.
        // ------------------------------------------------------------------
        Program forge_prog = build_forge_program();
        std::cout << "\n-- concrete source program --\n";
        print_program(forge_prog, forge, "forge program");
        Check src_check = validate_program(forge_prog, forge);
        ck(src_check.ok, "source program validates (SSA, arity, declared types)");
        ck(!forge_prog.instructions[0].operands.empty() &&
               forge_prog.instructions[0].operands[0].kind == OperandKind::Value &&
               forge_prog.instructions[0].operands[0].value == "t2",
           "graph input is genuinely unordered (#0 consumes t2 defined by #3)");

        // ------------------------------------------------------------------
        // 4. Hop A: graph -> linear.
        // ------------------------------------------------------------------
        std::cout << "\n-- hop A: graph/SSA -> linear three-address --\n";
        LinearHopOutcome hopA = lower_graph_to_linear(forge_prog, forge, mirth, gc,
                                                      budget);
        ck(hopA.ok && hopA.verdict == Verdict::Certified,
           "hop A certified (whole-program graph -> linear)");
        std::string sched;
        for (std::size_t i = 0; i < hopA.schedule.size(); ++i)
            sched += (i ? "," : "") + std::to_string(hopA.schedule[i]);
        std::cout << "  canonical effect-order-preserving schedule: [" << sched
                  << "]\n";
        ck(sched == "1,3,0,4,5,2,6,7,8",
           "schedule linearises the DAG deterministically and keeps store before "
           "load");
        Check lin_check = validate_linear(hopA.program, mirth);
        ck(lin_check.ok, "lowered program is valid AND linearly ordered in mirth");
        ck(hopA.program.instructions.size() == forge_prog.instructions.size(),
           "hop A preserves the instruction count");
        bool neg_pair_ok = false;
        for (const auto &m : hopA.mapping_used)
            if (m.source == "neg" && m.target == "neg" &&
                m.correspondence == "equivalence")
                neg_pair_ok = true;
        ck(neg_pair_ok, "neg is lowered as an 'equivalence' pair (Forge Neg -> Mirth "
                        "Sub(0,x)) discharged by a09 canonical reflexivity");
        print_program(hopA.program, mirth, "mirth linear program");
        ck(hopA.certificate.kind == "program_lowering" &&
               hopA.certificate.subject == "program:forge->mirth",
           "hop A certificate is kind=program_lowering subject=program:forge->mirth");
        ck(hopA.certificate.independently_checkable(),
           "hop A certificate evidence is self-consistent");
        ck(recheck_program_certificate(hopA.certificate, forge, mirth),
           "hop A certificate re-derives independently (re-runs the hop)");
        ck(hopA.detail.find("NOT") != std::string::npos &&
               hopA.detail.find("whole-program lowering are") != std::string::npos,
           "hop A detail separates operation correspondence from whole-program "
           "lowering");

        // tamper checks on the independent re-derivation
        Certificate tampered = hopA.certificate;
        tampered.verdict = Verdict::Unknown;
        ck(!recheck_program_certificate(tampered, forge, mirth),
           "tampered hop A verdict is rejected (evidence no longer matches)");
        Certificate forged = hopA.certificate;
        forged.target_hash = hopA.certificate.source_hash;
        forged.evidence = Certificate::compute_evidence(
            forged.source_hash, forged.target_hash, forged.verdict, forged.subject,
            forged.rules);
        ck(!recheck_program_certificate(forged, forge, mirth),
           "forged hop A target hash is rejected (re-derived program differs)");

        // ------------------------------------------------------------------
        // 5. Hop B: linear -> stack.
        // ------------------------------------------------------------------
        std::cout << "\n-- hop B: linear -> slot stack machine --\n";
        StackHopOutcome hopB = lower_linear_to_stack(hopA.program, mirth, stackvm, lc,
                                                     budget);
        ck(hopB.ok && hopB.verdict == Verdict::Certified,
           "hop B certified (whole-program linear -> stack)");
        print_stack(hopB.program, stackvm);
        StackCheck stack_check = verify_stack_program(hopB.program, stackvm);
        ck(stack_check.ok, "independent stack verification passes (def-use, heights, "
                           "types, empty stack at end)");
        ck(stack_check.max_height == 2,
           "max operand-stack height is 2 (argc of the widest operation)");
        ck(hopB.program.returns.size() == 1 && hopB.program.returns[0].value == "r",
           "the single returned value is bound to a stack slot");
        ck(hopB.bindings.size() == 8,
           "every one of the 8 defined values is bound to exactly one slot");
        ck(hopB.certificate.kind == "program_lowering" &&
               hopB.certificate.subject == "program:mirth->stackvm",
           "hop B certificate is kind=program_lowering subject=program:mirth->stackvm");
        ck(recheck_program_certificate(hopB.certificate, mirth, stackvm),
           "hop B certificate re-derives independently (re-runs the hop)");

        // The declared stack-discipline document is a CONTRACT, not executed
        // semantics: cross-check this module's OBSERVED pops/pushes (over the
        // emitted applications) against it. `select` and `trap` are exercised by
        // two extra programs so that every operation listed in the contract is
        // covered.
        Program sel;
        sel.ir = "mirth";
        sel.representation = "linear";
        sel.parameters = {Parameter{"cond", t_bool()}, Parameter{"a", t_int(32)},
                          Parameter{"b", t_int(32)}};
        sel.instructions.push_back(app("select",
                                       {value_operand("cond"), value_operand("a"),
                                        value_operand("b")},
                                       "s", t_int(32)));
        sel.returns = {"s"};
        StackHopOutcome sel_stack = lower_linear_to_stack(sel, mirth, stackvm, lc,
                                                          budget);
        ck(sel_stack.ok,
           "hop B lowers a declared bool operand ('select') without inserting a cast");
        Program tr;
        tr.ir = "mirth";
        tr.representation = "linear";
        tr.instructions.push_back(app("trap", {}, "", Type{}));
        StackHopOutcome tr_stack = lower_linear_to_stack(tr, mirth, stackvm, lc,
                                                         budget);
        ck(tr_stack.ok, "hop B lowers 'trap' (0 operands, 0 results, MayTrap)");
        Budget zero_steps = budget;
        zero_steps.max_steps = 0;
        auto zero_program = execute_program(tr, mirth, ProgramInputs{}, zero_steps);
        auto zero_stack = execute_stack(tr_stack.program, stackvm, ProgramInputs{}, zero_steps);
        ck(!zero_program.ok && zero_program.budget_exhausted && !zero_program.trapped,
           "program execution respects a zero-step budget before evaluating trap");
        ck(!zero_stack.ok && zero_stack.budget_exhausted && !zero_stack.trapped,
           "stack execution respects a zero-step budget before evaluating trap");

        {
            json::J se = json::parse(stack_effects_json);
            std::map<std::string, std::pair<long long, long long>> declared_eff;
            if (const auto *arr = se.array("operations"))
                for (const auto &j : *arr)
                    declared_eff[j.str("name")] = {j.num("pops", -1),
                                                   j.num("pushes", -1)};
            std::map<std::string, std::pair<std::size_t, std::size_t>> observed;
            auto observe = [&](const StackProgram &sp) {
                for (const auto &i : sp.instructions) {
                    if (i.kind != StackInstrKind::Apply) continue;
                    std::size_t pops = 0;
                    for (const auto &a : i.args)
                        if (a.from_stack) ++pops;
                    const OperationDecl *d = stackvm.find(i.op);
                    observed[i.op] = {pops, d ? d->results.size() : 0};
                }
            };
            observe(hopB.program);
            observe(sel_stack.program);
            observe(tr_stack.program);
            std::size_t checked = 0, agreed = 0;
            std::string diff;
            for (const auto &kv : observed) {
                auto it = declared_eff.find(kv.first);
                if (it == declared_eff.end()) continue;
                ++checked;
                const bool same =
                    static_cast<long long>(kv.second.first) == it->second.first &&
                    static_cast<long long>(kv.second.second) == it->second.second;
                if (same)
                    ++agreed;
                else
                    diff += kv.first + " observed(" + std::to_string(kv.second.first) +
                            "/" + std::to_string(kv.second.second) + ") contract(" +
                            std::to_string(it->second.first) + "/" +
                            std::to_string(it->second.second) + ") ";
            }
            ck(checked == 8 && checked == agreed,
               "observed stack discipline agrees with stack_effects.json on all " +
                   std::to_string(checked) + " listed operations" +
                   (diff.empty() ? "" : (" [" + diff + "]")));
        }

        // Concrete evidence for the two extra operations (bool select, trap).
        {
            std::vector<ProgramInputs> sel_in;
            ProgramInputs s1;
            s1.parameters = {Value{1, 1}, Value{0x11111111u, 32},
                             Value{0x22222222u, 32}};
            ProgramInputs s0 = s1;
            s0.parameters[0] = Value{0, 1};
            sel_in = {s1, s0};
            CorrespondenceEvidence ev = correspondence_stack(sel, mirth,
                                                             sel_stack.program,
                                                             stackvm, sel_in,
                                                             budget);
            ck(ev.all_equivalent(),
               "bool 'select' lowers with identical results for cond=1 and cond=0");
            ck(ev.samples[0].source.results[0].bits == 0x11111111u &&
                   ev.samples[1].source.results[0].bits == 0x22222222u,
               "select truth table is real: cond=1 -> a, cond=0 -> b");
            CorrespondenceEvidence tev = correspondence_stack(tr, mirth,
                                                              tr_stack.program,
                                                              stackvm,
                                                              {ProgramInputs{}},
                                                              budget);
            ck(tev.all_equivalent() && tev.samples[0].source.trapped &&
                   tev.samples[0].target.trapped,
               "trap lowers to an identical trapping observation");
            ck(tr_stack.certificate.independently_checkable() &&
                   recheck_program_certificate(tr_stack.certificate, mirth, stackvm),
               "the trap hop certificate also re-derives independently");
        }

        // ------------------------------------------------------------------
        // 6. Whole pipeline + bounded concrete correspondence evidence.
        // ------------------------------------------------------------------
        std::cout << "\n-- whole pipeline with bounded concrete evidence --\n";
        const std::vector<ProgramInputs> inputs = evidence_inputs();
        WholeProgramOutcome whole = lower_whole_program(
            forge_prog, forge, mirth, stackvm, gc, lc, budget, inputs);
        ck(whole.ok && whole.verdict == Verdict::Certified,
           "whole pipeline certified (both hops + all sampled runs agree)");
        ck(whole.certificates.size() == 2, "whole pipeline carries 2 hop certificates");
        report_evidence(whole.graph_evidence, "hop A evidence (forge vs mirth)");
        report_evidence(whole.stack_evidence, "hop B evidence (forge vs stackvm)");
        ck(whole.graph_evidence.all_equivalent(),
           "hop A: 8/8 sampled inputs produce identical results, memory, trap and "
           "effect trace");
        ck(whole.stack_evidence.all_equivalent(),
           "hop B: 8/8 sampled inputs produce identical results, memory, trap and "
           "effect trace");
        ck(whole.stack_evidence.statement.find("BOUNDED CONCRETE EVIDENCE ONLY") !=
                   std::string::npos &&
               whole.stack_evidence.statement.find("NOT a universal-equivalence") !=
                   std::string::npos,
           "evidence statement says BOUNDED / NOT a universal-equivalence proof");
        ck(whole.detail.find("not operation-level") != std::string::npos ||
               whole.detail.find("PROGRAM-level transformation") !=
                   std::string::npos,
           "whole-program detail states it is a PROGRAM-level transformation");
        ck(whole.detail.find("No native/binary decoding") != std::string::npos,
           "whole-program detail disclaims native/binary decoding");

        // Fixture sanity: independently computed expected values for sample 0.
        // t1=7*5=35, t2=35+3=38, t3=38^35=5, t4=-5=0xFFFFFFFB,
        // r = 0xFFFFFFFB - 38 = 0xFFFFFFD5.
        {
            const ProgramObservation &src = whole.graph_evidence.samples[0].source;
            ck(src.ok && src.results.size() == 1 &&
                   src.results[0].bits == 0xFFFFFFD5u &&
                   src.results[0].width == 32,
               "sample 0 source result equals the independently computed 0xFFFFFFD5");
            ck(src.memory.count(4) && src.memory.at(4) == 0xFFFFFFFBu,
               "sample 0 memory[4] equals the independently computed 0xFFFFFFFB");
        }
        // Memory is observable: an unwritten address stays zero-initialised.
        {
            const ProgramObservation &src = whole.graph_evidence.samples[2].source;
            ck(src.memory.size() == 0 || src.memory.begin()->first == 4,
               "memory observation only contains the (single) written address");
        }

        // Determinism: rerunning both hops yields byte-identical programs.
        LinearHopOutcome hopA2 = lower_graph_to_linear(forge_prog, forge, mirth, gc,
                                                       budget);
        StackHopOutcome hopB2 = lower_linear_to_stack(hopA2.program, mirth, stackvm,
                                                      lc, budget);
        ck(hopA2.ok && program_form(hopA2.program) == program_form(hopA.program),
           "hop A is deterministic (identical lowered program form)");
        ck(hopB2.ok && stack_form(hopB2.program) == stack_form(hopB.program),
           "hop B is deterministic (identical stack program form)");
        ck(hopA2.certificate.evidence == hopA.certificate.evidence &&
               hopB2.certificate.evidence == hopB.certificate.evidence,
           "certificate evidence is deterministic across runs");

        // Evidence can REFUTE: corrupt the stack program and observe the sampler.
        {
            StackProgram broken = hopB.program;
            bool renamed = false;
            for (auto &i : broken.instructions)
                if (i.kind == StackInstrKind::Apply && i.op == "add") {
                    i.op = "sub";
                    renamed = true;
                    break;
                }
            ck(renamed, "located an 'add' application to corrupt (negative control)");
            CorrespondenceEvidence bad = correspondence_stack(forge_prog, forge,
                                                              broken, stackvm,
                                                              inputs, budget);
            ck(!bad.all_equivalent(),
               "bounded evidence REFUTES a corrupted lowering (add->sub): " +
                   bad.summary());
            bool saw_reason = false;
            for (const auto &s : bad.samples)
                if (!s.equivalent && !s.mismatch.empty()) saw_reason = true;
            ck(saw_reason, "refutation carries an explicit mismatch reason");
        }

        std::cout << "\n  whole-program detail:\n";
        {
            std::istringstream is(whole.detail);
            std::string line;
            while (std::getline(is, line)) std::cout << "    " << line << "\n";
        }

        // ------------------------------------------------------------------
        // 7. Explicit refusals. Each case must fail closed with a diagnostic;
        //    no approximation, no silent substitution.
        // ------------------------------------------------------------------
        std::cout << "\n-- rejections (must be explicit, never approximated) --\n";
        auto rejects = [&](bool failed, const std::string &text,
                           const std::string &needle, const std::string &label) {
            const bool hit = failed && text.find(needle) != std::string::npos;
            ck(hit, label + "  [diagnostic: " +
                         (hit ? needle : ("expected '" + needle + "' in '" + text +
                                          "'")) + "]");
        };

        {
            // (a) no mapping at all
            ProgramLoweringContract empty;
            LinearHopOutcome r = lower_graph_to_linear(forge_prog, forge, mirth,
                                                       empty, budget);
            rejects(!r.ok && r.verdict == Verdict::Unknown, r.detail,
                    "no usable mapping", "empty/unknown-protocol contract refused");
        }
        {
            // (b) contract bound to a different hop
            LinearHopOutcome r = lower_graph_to_linear(forge_prog, forge, mirth, lc,
                                                       budget);
            rejects(!r.ok, r.detail, "contract/IR mismatch",
                    "using the mirth->stackvm contract for forge->mirth refused");
        }
        {
            // (c) a linear program passed to the graph hop
            LinearHopOutcome r = lower_graph_to_linear(hopA.program, mirth, stackvm,
                                                       lc, budget);
            rejects(!r.ok, r.detail, "representation mismatch",
                    "hop A refuses a program tagged 'linear'");
        }
        {
            // (d) hop B refuses a program tagged 'graph'
            Program tagged = hopA.program;
            tagged.representation = "graph";
            StackHopOutcome r = lower_linear_to_stack(tagged, mirth, stackvm, lc,
                                                      budget);
            rejects(!r.ok, r.detail, "representation mismatch",
                    "hop B refuses a program tagged 'graph'");
        }
        {
            // (e) node budget
            Budget tight;
            tight.max_nodes = 3;
            LinearHopOutcome r = lower_graph_to_linear(forge_prog, forge, mirth, gc,
                                                       tight);
            rejects(!r.ok, r.detail, "budget exceeded",
                    "node-budget exhaustion refused");
        }
        {
            // (f) operation with no lowering mapping (sext is absent from the
            //     mirth->stackvm contract): refuse, do not emulate.
            Program q;
            q.ir = "mirth";
            q.representation = "linear";
            q.parameters = {Parameter{"x", t_int(32)}};
            q.instructions.push_back(app("sext", {value_operand("x")}, "t", t_int(64)));
            q.returns = {"t"};
            StackHopOutcome r = lower_linear_to_stack(q, mirth, stackvm, lc, budget);
            rejects(!r.ok, r.detail, "no lowering mapping for operation 'sext'",
                    "operation missing from the contract refused (sext)");
        }
        {
            // (g) operation missing from the target declaration
            Program q;
            q.ir = "mirth";
            q.representation = "linear";
            q.parameters = {Parameter{"x", t_int(32)}};
            q.instructions.push_back(app("sext", {value_operand("x")}, "t", t_int(64)));
            q.returns = {"t"};
            ProgramLoweringContract c;
            c.source = "mirth";
            c.target = "stackvm";
            c.mapping = {{"sext", "sext", "identity"}};
            StackHopOutcome r = lower_linear_to_stack(q, mirth, stackvm, c, budget);
            rejects(!r.ok, r.detail, "does not declare operation 'sext'",
                    "operation missing from the target IR refused (sext)");
        }
        {
            // (h) declared-operand type mismatch
            Program q;
            q.ir = "mirth";
            q.representation = "linear";
            q.parameters = {Parameter{"x", t_int(64)}, Parameter{"y", t_int(64)}};
            q.instructions.push_back(app("add", {value_operand("x"), value_operand("y")},
                                         "t", t_int(32)));
            q.returns = {"t"};
            StackHopOutcome r = lower_linear_to_stack(q, mirth, stackvm, lc, budget);
            rejects(!r.ok, r.detail, "type mismatch",
                    "int:64 operands on an int:32 operation refused");
        }
        {
            // (i) arity mismatch
            Program q;
            q.ir = "mirth";
            q.representation = "linear";
            q.parameters = {Parameter{"x", t_int(32)}};
            q.instructions.push_back(app("add", {value_operand("x")}, "t", t_int(32)));
            q.returns = {"t"};
            StackHopOutcome r = lower_linear_to_stack(q, mirth, stackvm, lc, budget);
            rejects(!r.ok, r.detail, "arity mismatch", "one-operand 'add' refused");
        }
        {
            // (j) undefined value
            Program q;
            q.ir = "mirth";
            q.representation = "linear";
            q.parameters = {Parameter{"x", t_int(32)}};
            q.instructions.push_back(app("add", {value_operand("z"), value_operand("x")},
                                         "t", t_int(32)));
            q.returns = {"t"};
            StackHopOutcome r = lower_linear_to_stack(q, mirth, stackvm, lc, budget);
            rejects(!r.ok, r.detail, "uses undefined value 'z'",
                    "undefined operand value refused");
        }
        {
            // (k) SSA violation
            Program q;
            q.ir = "mirth";
            q.representation = "linear";
            q.parameters = {Parameter{"x", t_int(32)}};
            q.instructions.push_back(app("add", {value_operand("x"), value_operand("x")},
                                         "t", t_int(32)));
            q.instructions.push_back(app("sub", {value_operand("x"), value_operand("x")},
                                         "t", t_int(32)));
            q.returns = {"t"};
            StackHopOutcome r = lower_linear_to_stack(q, mirth, stackvm, lc, budget);
            rejects(!r.ok, r.detail, "SSA violation", "double definition of 't' refused");
        }
        {
            // (l) declared-type mismatch through a bool operand (select.cond):
            //     an int:32 comparison result is NOT silently re-typed as bool.
            Program q;
            q.ir = "mirth";
            q.representation = "linear";
            q.parameters = {Parameter{"a", t_int(32)}, Parameter{"b", t_int(32)}};
            q.instructions.push_back(app("eq", {value_operand("a"), value_operand("b")},
                                         "c", t_int(32)));
            q.instructions.push_back(app("select",
                                         {value_operand("c"), value_operand("a"),
                                          value_operand("b")},
                                         "s", t_int(32)));
            q.returns = {"s"};
            StackHopOutcome r = lower_linear_to_stack(q, mirth, stackvm, lc, budget);
            rejects(!r.ok, r.detail, "requires bool",
                    "int:32 predicate fed to a bool operand refused (no implicit cast)");
        }
        {
            // (m) an immediate bound to a non-integer operand
            Program q;
            q.ir = "mirth";
            q.representation = "linear";
            q.parameters = {Parameter{"a", t_int(32)}, Parameter{"b", t_int(32)}};
            q.instructions.push_back(app("select",
                                         {immediate_operand(1, t_bool()),
                                          value_operand("a"), value_operand("b")},
                                         "s", t_int(32)));
            q.returns = {"s"};
            StackHopOutcome r = lower_linear_to_stack(q, mirth, stackvm, lc, budget);
            rejects(!r.ok, r.detail, "non-integer type",
                    "immediate of declared bool type refused");
        }
        {
            // (n) cyclic data dependence
            Program g;
            g.ir = "forge";
            g.representation = "graph";
            g.parameters = {Parameter{"a", t_int(32)}};
            g.instructions.push_back(app("add", {value_operand("t2"), value_operand("a")},
                                         "t1", t_int(32)));
            g.instructions.push_back(app("add", {value_operand("t1"), value_operand("a")},
                                         "t2", t_int(32)));
            g.returns = {"t1"};
            LinearHopOutcome r = lower_graph_to_linear(g, forge, mirth, gc, budget);
            rejects(!r.ok, r.detail, "cyclic data dependence",
                    "cyclic graph refused (loops out of scope)");
        }
        {
            // (o) effect-order conflict: an earlier effectful instruction (udiv,
            //     MayTrap) depends on a later effectful instruction (load).
            Program g;
            g.ir = "forge";
            g.representation = "graph";
            g.parameters = {Parameter{"a", t_int(32)}};
            g.instructions.push_back(app("udiv", {value_operand("a"), value_operand("d")},
                                         "q", t_int(32)));
            g.instructions.push_back(app("load", {value_operand("k")}, "d", t_int(32)));
            g.instructions.push_back(app("const", {immediate_operand(4, 32u)}, "k",
                                         t_int(32)));
            g.returns = {"q"};
            LinearHopOutcome r = lower_graph_to_linear(g, forge, mirth, gc, budget);
            rejects(!r.ok, r.detail, "effect-order conflict",
                    "reordering observable effects refused");
        }
        {
            // (p) a 'linear' program that is not linearly ordered
            Program permuted = hopA.program;
            std::swap(permuted.instructions[0], permuted.instructions[1]);
            StackHopOutcome r = lower_linear_to_stack(permuted, mirth, stackvm, lc,
                                                     budget);
            rejects(!r.ok, r.detail, "not in canonical order",
                    "permuted 'linear' program refused (ordering obligation)");
        }
        {
            // (q) stack underflow in a hand-written stack program
            StackProgram bad;
            bad.ir = "stackvm";
            bad.source_ir = "mirth";
            bad.slot_count = 1;
            StackInstr a;
            a.kind = StackInstrKind::Apply;
            a.op = "add";
            StackArg s1;
            s1.from_stack = true;
            s1.type = t_int(32);
            a.args = {s1, s1};
            bad.instructions = {a};
            bad.returns = {SlotBinding{"t", 0, t_int(32)}};
            StackCheck sc = verify_stack_program(bad, stackvm);
            rejects(!sc.ok, sc.error_text(), "stack underflow",
                    "stack underflow detected by verification");
            ProgramObservation obs = execute_stack(bad, stackvm, ProgramInputs{},
                                                    budget);
            rejects(!obs.ok, obs.error, "invalid stack program",
                    "execution refuses an invalid stack program");
        }
        {
            // (r) slot read before write, and a write to a parameter slot
            StackProgram bad;
            bad.ir = "stackvm";
            bad.source_ir = "mirth";
            bad.slot_count = 2;
            StackInstr rd;
            rd.kind = StackInstrKind::PushSlot;
            rd.slot = 1;
            bad.instructions = {rd};
            StackCheck sc = verify_stack_program(bad, stackvm);
            rejects(!sc.ok, sc.error_text(), "before it is written",
                    "slot read before write detected");

            StackProgram bad2;
            bad2.ir = "stackvm";
            bad2.source_ir = "mirth";
            bad2.slot_count = 2;
            bad2.parameters = {SlotBinding{"x", 0, t_int(32)}};
            StackInstr rd2;
            rd2.kind = StackInstrKind::PushSlot;
            rd2.slot = 0;
            StackInstr wr;
            wr.kind = StackInstrKind::StoreSlot;
            wr.slot = 0;
            wr.type = t_int(32);
            bad2.instructions = {rd2, wr};
            StackCheck sc2 = verify_stack_program(bad2, stackvm);
            rejects(!sc2.ok, sc2.error_text(), "parameter slot",
                    "writing a read-only parameter slot detected");
        }
        {
            // (s) input arity mismatch at execution time
            ProgramObservation obs =
                execute_program(forge_prog, forge, ProgramInputs{}, budget);
            rejects(!obs.ok, obs.error, "input arity",
                    "execution refuses the wrong number of inputs");
        }

        // ------------------------------------------------------------------
        // 8. Summary.
        // ------------------------------------------------------------------
        std::cout << "\n=== summary: " << PASS << " passed, " << FAIL
                  << " failed ===\n";
        std::cout << "Equivalence evidence: bounded execution of "
                  << inputs.size() << " deterministic inputs per hop, executed "
                     "under dynamo::sem::eval; results, memory, trap status and "
                     "effect traces compared.\n";
        std::cout << "That evidence is NOT a universal-equivalence proof; the "
                     "certified claim is the structural + per-operation obligation "
                     "set, re-derivable via recheck_program_certificate().\n";
        std::cout << "NOT claimed: native/binary decoding, whole-program lifting, "
                     "loops, calls, recursion.\n";
        return FAIL == 0 ? 0 : 1;
    } catch (const std::exception &e) {
        std::cout << "[FAIL] exception: " << e.what() << "\n";
        return 1;
    }
}
