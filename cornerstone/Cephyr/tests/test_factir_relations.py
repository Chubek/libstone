#!/usr/bin/env python3
"""Property tests for FactIR's typed relations.

The test compiles a small consumer against ``FactIR.hpp`` with
``-std=c++20 -I cornerstone/Cephyr`` and runs it. The consumer builds an
Archon MIR module (the same struct the verified MIR visitor hands out) and
checks:

  * deterministic, status-first export ordering;
  * stable identifiers that do not depend on insertion order;
  * proof-status separation (proven / conservative / statistical);
  * immutable snapshot semantics: extending a snapshot leaves existing
    snapshots and their iterators untouched.

The test fails if any of those properties break.
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
CEPHYR = HERE.parent
REPO = CEPHYR.parents[1]

CONSUMER = r'''
#include "FactIR.hpp"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace cephyr::factir;

namespace {

int failures = 0;

void check(bool condition, const char *what)
{
    std::cout << (condition ? "ok " : "FAIL ") << what << "\n";
    if (!condition)
        ++failures;
}

// --- module under test -----------------------------------------------------
// function 0 "loop": a self-loop block 1 with a block-parameter induction
// variable, a constant step, one latch and one preheader.
const ArchonMIRType loop_types[] = {ARCHON_MIR_I64, ARCHON_MIR_I64, ARCHON_MIR_I64,
                                    ARCHON_MIR_I64, ARCHON_MIR_I64, ARCHON_MIR_I64};
const ArchonValue loop_b1_params[] = {1};
const ArchonValue loop_edge0_args[] = {0};
const ArchonValue loop_edge1_args[] = {3};
const ArchonMIRInst loop_b0[] = {
    {ARCHON_MIR_CONST, 0, ARCHON_MIR_NONE, ARCHON_MIR_NONE, 0, nullptr, nullptr, 0},
};
const ArchonMIRInst loop_b1[] = {
    {ARCHON_MIR_CONST, 2, ARCHON_MIR_NONE, ARCHON_MIR_NONE, 1, nullptr, nullptr, 0},
    {ARCHON_MIR_ADD, 3, 1, 2, 0, nullptr, nullptr, 0},
    {ARCHON_MIR_CONST, 5, ARCHON_MIR_NONE, ARCHON_MIR_NONE, 10, nullptr, nullptr, 0},
    {ARCHON_MIR_ULT, 4, 3, 5, 0, nullptr, nullptr, 0},
};
const ArchonMIRTerm loop_t0 = {ARCHON_MIR_BR, ARCHON_MIR_NONE, {1, loop_edge0_args, 1},
                               {0, nullptr, 0}};
const ArchonMIRTerm loop_t1 = {ARCHON_MIR_CBR, 4, {1, loop_edge1_args, 1}, {2, nullptr, 0}};
const ArchonMIRTerm loop_t2 = {ARCHON_MIR_RETURN, 3, {0, nullptr, 0}, {0, nullptr, 0}};
const ArchonMIRBlock loop_blocks[] = {
    {nullptr, 0, loop_b0, 1, loop_t0},
    {loop_b1_params, 1, loop_b1, 4, loop_t1},
    {nullptr, 0, nullptr, 0, loop_t2},
};

// function 1 "caller": one direct call and one indirect call.
const ArchonMIRType caller_types[] = {ARCHON_MIR_PTR, ARCHON_MIR_I64, ARCHON_MIR_I64};
const ArchonValue caller_arg0[] = {0};
const ArchonValue caller_arg1[] = {1};
const ArchonMIRInst caller_b0[] = {
    {ARCHON_MIR_CALL, 1, ARCHON_MIR_NONE, ARCHON_MIR_NONE, 0, "witness", caller_arg0, 1},
    {ARCHON_MIR_CALL_INDIRECT, 2, 0, ARCHON_MIR_NONE, 0, nullptr, caller_arg1, 1},
};
const ArchonMIRTerm caller_t0 = {ARCHON_MIR_RETURN, 1, {0, nullptr, 0}, {0, nullptr, 0}};
const ArchonMIRBlock caller_blocks[] = {{nullptr, 0, caller_b0, 2, caller_t0}};

// function 2 "writer": stores its second parameter.
const ArchonMIRType writer_types[] = {ARCHON_MIR_PTR, ARCHON_MIR_I64};
const ArchonMIRInst writer_b0[] = {
    {ARCHON_MIR_STORE, ARCHON_MIR_NONE, 0, 1, 0, nullptr, nullptr, 0},
};
const ArchonMIRTerm writer_t0 = {ARCHON_MIR_RETURN, ARCHON_MIR_NONE, {0, nullptr, 0},
                                 {0, nullptr, 0}};
const ArchonMIRBlock writer_blocks[] = {{nullptr, 0, writer_b0, 1, writer_t0}};

const ArchonMIRFunction functions[] = {
    {"loop", ARCHON_MIR_I64, loop_types, 6, 0, loop_blocks, 3, nullptr, 0},
    {"caller", ARCHON_MIR_I64, caller_types, 3, 1, caller_blocks, 1, nullptr, 0},
    {"writer", ARCHON_MIR_VOID, writer_types, 2, 2, writer_blocks, 1, nullptr, 0},
};
const ArchonMIRModule module = {ARCHON_MIR_SCHEMA_VERSION, functions, 3, nullptr, 0,
                                nullptr, 0};

const FunctionEffectRow *effect_of(const Relation<FunctionEffectRow> &relation,
                                   std::size_t function)
{
    for (const auto &row : relation)
        if (row.function == function)
            return &row;
    return nullptr;
}

} // namespace

int main()
{
    const RelationSet set = build_relations(module);

    // --- loop headers ------------------------------------------------------
    check(set.loop_headers().size() == 1, "exactly one loop header");
    const LoopHeaderRow &loop = *set.loop_headers().begin();
    check(loop.status == ProofStatus::proven, "loop header is proven");
    check(loop.function == 0 && loop.block == 1, "loop header identity");
    check(loop.latches == 1 && loop.body_size == 1 && loop.depth == 1, "loop header shape");
    check(set.loop_headers().count(ProofStatus::conservative) == 0,
          "loop header is not conservative");

    // --- induction variables ----------------------------------------------
    check(set.induction_variables().size() == 1, "exactly one induction variable");
    const InductionVariableRow &iv = *set.induction_variables().begin();
    check(iv.status == ProofStatus::proven, "induction variable is proven");
    check(iv.header == 1 && iv.phi == 1 && iv.step == 1 && iv.constant_step,
          "induction variable shape");

    // --- call targets ------------------------------------------------------
    check(set.call_targets().size() == 2, "two call targets");
    check(set.call_targets().begin()->status == ProofStatus::proven,
          "proven call target sorts first");
    check(set.call_targets().count(ProofStatus::proven) == 1,
          "one proven call target");
    check(set.call_targets().count(ProofStatus::conservative) == 1,
          "one conservative call target");
    const Relation<CallTargetRow> direct = set.call_targets().filtered(ProofStatus::proven);
    check(direct.size() == 1 && direct.begin()->callee == "witness" &&
              direct.begin()->kind == CallKind::direct,
          "direct call names its callee");
    const Relation<CallTargetRow> indirect = set.call_targets().filtered(ProofStatus::conservative);
    check(indirect.size() == 1 && indirect.begin()->callee.empty() &&
              indirect.begin()->kind == CallKind::indirect,
          "indirect call has no proven callee");

    // --- function effects --------------------------------------------------
    check(set.function_effects().size() == 3, "one effect row per function");
    check(set.function_effects().count(ProofStatus::proven) == 0,
          "function effects are never proven");
    check(set.function_effects().count(ProofStatus::conservative) == 3,
          "function effects are conservative");
    const FunctionEffectRow *loop_effect = effect_of(set.function_effects(), 0);
    const FunctionEffectRow *caller_effect = effect_of(set.function_effects(), 1);
    const FunctionEffectRow *writer_effect = effect_of(set.function_effects(), 2);
    check(loop_effect && loop_effect->pure && loop_effect->returns_value,
          "loop is pure and returns a value");
    check(caller_effect && !caller_effect->pure && caller_effect->calls_direct &&
              caller_effect->calls_indirect && caller_effect->may_trap,
          "caller is effectful");
    check(writer_effect && writer_effect->writes_memory && !writer_effect->reads_memory &&
              !writer_effect->pure,
          "writer stores");

    // --- escaping values ---------------------------------------------------
    check(set.escaping_values().size() == 5, "five escaping values");
    check(set.escaping_values().count(ProofStatus::conservative) == 5,
          "escaping values are conservative");
    check(set.escaping_values().count(ProofStatus::proven) == 0,
          "escaping values are not proven");

    // --- proof-status contract --------------------------------------------
    check(authorizes_rewrite(ProofStatus::proven), "proven authorizes a rewrite");
    check(!authorizes_rewrite(ProofStatus::conservative),
          "conservative does not authorize a rewrite");
    check(!authorizes_rewrite(ProofStatus::statistical),
          "statistical does not authorize a rewrite");

    // --- branch probabilities are statistical only ------------------------
    check(set.branch_probabilities().empty(), "no branch probabilities from MIR");
    RelationSetBuilder profile;
    profile.add(BranchProbabilityRow{0, 1, 2, 0.75, ProofStatus::statistical});
    const RelationSet measured = profile.freeze();
    check(measured.branch_probabilities().size() == 1, "profile row attached");
    check(measured.branch_probabilities().count(ProofStatus::statistical) == 1,
          "profile row is statistical");
    check(measured.branch_probabilities().count(ProofStatus::proven) == 0,
          "profile row is not proven");
    bool rejected = false;
    try {
        RelationSetBuilder bad;
        bad.add(BranchProbabilityRow{0, 1, 2, 0.5, ProofStatus::proven});
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    check(rejected, "non-statistical branch probability rejected");
    rejected = false;
    try {
        RelationSetBuilder bad;
        bad.add(BranchProbabilityRow{0, 1, 2, 1.5, ProofStatus::statistical});
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    check(rejected, "out-of-range branch probability rejected");

    // --- stable identifiers ------------------------------------------------
    check(set.loop_headers().find(loop.stable_id()) == &loop, "stable id lookup");
    check(set.call_targets().begin()->stable_id() !=
              (set.call_targets().begin() + 1)->stable_id(),
          "stable ids are unique within a relation");

    // --- deterministic ordering, independent of insertion order -----------
    RelationSetBuilder reversed;
    for (auto it = set.loop_headers().rows().rbegin(); it != set.loop_headers().rows().rend(); ++it)
        reversed.add(*it);
    for (auto it = set.induction_variables().rows().rbegin();
         it != set.induction_variables().rows().rend(); ++it)
        reversed.add(*it);
    for (auto it = set.call_targets().rows().rbegin(); it != set.call_targets().rows().rend(); ++it)
        reversed.add(*it);
    for (auto it = set.function_effects().rows().rbegin();
         it != set.function_effects().rows().rend(); ++it)
        reversed.add(*it);
    for (auto it = set.escaping_values().rows().rbegin();
         it != set.escaping_values().rows().rend(); ++it)
        reversed.add(*it);
    const RelationSet mirror = reversed.freeze();
    check(mirror.dump() == set.dump(), "insertion order does not change the export");
    check(mirror.loop_headers().begin()->stable_id() == loop.stable_id(),
          "insertion order does not change a stable id");

    // --- immutable snapshots ----------------------------------------------
    RelationSet s1 = build_relations(module);
    const auto iterator = s1.call_targets().begin();
    const CallTargetRow before = *iterator;
    const std::size_t size_before = s1.size();
    const std::string dump_before = s1.dump();
    const RelationSet s2 = s1.extended(measured);
    check(s1.size() == size_before, "earlier snapshot keeps its size");
    check(iterator->callee == before.callee && iterator->status == before.status,
          "earlier snapshot iterator stays valid");
    check(s1.dump() == dump_before, "earlier snapshot keeps its contents");
    check(s2.size() == size_before + 1, "extended snapshot gains the new row");
    check(s2.branch_probabilities().size() == 1, "extended snapshot keeps the profile row");
    check(s2.call_targets().size() == s1.call_targets().size(),
          "extended snapshot keeps the original rows");

    // --- empty snapshot ----------------------------------------------------
    const RelationSet empty;
    check(empty.empty() && empty.size() == 0, "default snapshot is empty");
    check(empty.loop_headers().begin() == empty.loop_headers().end(),
          "empty relation has empty iterators");

    std::cout << "DUMP-BEGIN\n" << set.dump() << "DUMP-END\n";
    if (failures) {
        std::cout << "failures=" << failures << "\n";
        return 1;
    }
    std::cout << "all-relations-ok\n";
    return 0;
}
'''


def include_flags():
    return [
        "-I", str(CEPHYR),
        "-I", str(CEPHYR / "include"),
        "-I", str(REPO / "cornerstone" / "Archon" / "archon" / "irgen" / "native"),
        "-I", str(REPO),
        "-I", str(REPO / "third_party" / "satie" / "include"),
        "-I", str(REPO / "third_party" / "satie" / "third_party" / "memtkx" / "include"),
        "-I", str(REPO / "weighstone"),
    ]


def compiler():
    for candidate in (os.environ.get("CXX"), "c++", "g++", "clang++"):
        if candidate and shutil.which(candidate):
            return shutil.which(candidate)
    return None


class FactIRRelationTests(unittest.TestCase):
    def test_typed_relation_properties(self):
        cxx = compiler()
        if not cxx:
            self.skipTest("no C++ compiler available")
        with tempfile.TemporaryDirectory(prefix="cephyr-factir-relations-") as tmp:
            tmp = Path(tmp)
            source = tmp / "consumer.cpp"
            source.write_text(CONSUMER, encoding="ascii")
            binary = tmp / "consumer"
            build = subprocess.run(
                [cxx, "-std=c++20", *include_flags(), "-O0", "-o", str(binary), str(source)],
                capture_output=True, text=True, timeout=180,
            )
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)

            run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertNotIn("FAIL ", run.stdout)
            self.assertIn("all-relations-ok", run.stdout)

            # Independent checks on the exported text: status-first ordering,
            # one proof class per row, and unique stable ids.
            dump = run.stdout.split("DUMP-BEGIN\n", 1)[1].split("DUMP-END", 1)[0]
            order = {"proven": 0, "conservative": 1, "statistical": 2}
            sections = {}
            current = None
            for line in dump.splitlines():
                if line.startswith("[") and line.endswith("]"):
                    current = line[1:-1]
                    sections[current] = []
                elif line.strip():
                    self.assertIsNotNone(current)
                    sections[current].append(line)
            self.assertEqual(
                sorted(sections),
                ["branch_probability", "call_target", "escaping_value",
                 "function_effect", "induction_variable", "loop_header"],
            )
            for name, rows in sections.items():
                ranks = []
                ids = []
                for row in rows:
                    self.assertTrue(row.startswith("("), row)
                    status = row[1:].split(",", 1)[0]
                    self.assertIn(status, order, f"{name}: {row}")
                    ranks.append(order[status])
                    ids.append(row.rsplit(",", 1)[1].rstrip(")"))
                self.assertEqual(ranks, sorted(ranks), f"{name} is not status-ordered")
                self.assertEqual(len(ids), len(set(ids)), f"{name} has duplicate ids")

            self.assertEqual(len(sections["loop_header"]), 1)
            self.assertTrue(sections["loop_header"][0].startswith("(proven, "))
            self.assertEqual(len(sections["induction_variable"]), 1)
            self.assertTrue(sections["induction_variable"][0].startswith("(proven, "))
            self.assertEqual(
                [row.split(",")[0] for row in sections["call_target"]],
                ["(proven", "(conservative"],
            )
            self.assertTrue(all(row.startswith("(conservative, ")
                                for row in sections["function_effect"]))
            self.assertTrue(all(row.startswith("(conservative, ")
                                for row in sections["escaping_value"]))
            self.assertEqual(sections["branch_probability"], [])

    def test_header_is_self_contained(self):
        """FactIR.hpp still compiles alone with the documented flags."""
        cxx = compiler()
        if not cxx:
            self.skipTest("no C++ compiler available")
        with tempfile.TemporaryDirectory(prefix="cephyr-factir-header-") as tmp:
            source = Path(tmp) / "header.cpp"
            source.write_text('#include "FactIR.hpp"\nint main() { return 0; }\n',
                              encoding="ascii")
            build = subprocess.run(
                [cxx, "-std=c++20", *include_flags(), "-fsyntax-only", str(source)],
                capture_output=True, text=True, timeout=180,
            )
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0], *sys.argv[1:]])
