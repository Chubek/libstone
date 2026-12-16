from __future__ import annotations

import json
import unittest

from domainlet.bindlet_base import AnalysisContext, InputKind
from domainlet.bindlets.ilkern_bindlets import ILKERN_MODULES, get_ilkern_bindlet
from domainlet.ilkern.backend.arch_bridge import KERNEL as ARCH_BRIDGE
from domainlet.ilkern.backend.isel_suite import KERNEL as ISEL_SUITE
from domainlet.ilkern.backend.perf_profile import KERNEL as PERF_PROFILE
from domainlet.ilkern.compute.compute_ir import KERNEL as COMPUTE_IR
from domainlet.ilkern.frontend.ast_schema_import import KERNEL as AST_SCHEMA_IMPORT
from domainlet.ilkern.frontend.lexical_import import KERNEL as LEXICAL_IMPORT
from domainlet.ilkern.frontend.rewrite_import import KERNEL as REWRITE_IMPORT
from domainlet.ilkern.frontend.semantic_import import KERNEL as SEMANTIC_IMPORT
from domainlet.ilkern.frontend.validation_import import KERNEL as VALIDATION_IMPORT
from domainlet.ilkern.forms.anf_ir import KERNEL as ANF_IR
from domainlet.ilkern.forms.cps_ir import KERNEL as CPS_IR
from domainlet.ilkern.graphs.sea_of_nodes import KERNEL as SEA_OF_NODES
from domainlet.ilkern.memory.allocator_ffi import KERNEL as MEMORY_ALLOCATOR_FFI
from domainlet.ilkern.memory.card_table import KERNEL as MEMORY_CARD_TABLE
from domainlet.ilkern.memory.generational_plan import KERNEL as MEMORY_GENERATIONAL
from domainlet.ilkern.memory.mark_sweep_plan import KERNEL as MEMORY_MARK_SWEEP
from domainlet.ilkern.ssa.advanced_ssa import KERNEL as ADVANCED_SSA
from domainlet.ilkern.typed.typed_ir import KERNEL as TYPED_IR


def _module() -> dict:
    return {
        "functions": [
            {
                "name": "main",
                "blocks": [
                    {
                        "name": "entry",
                        "successors": ["exit"],
                        "condition": "%cmp",
                        "instructions": [
                            {"op": "const", "result": "%a", "value": 1},
                            {"op": "add", "result": "%b", "operands": ["%a", 2]},
                            {"op": "store", "operands": ["%b"]},
                        ],
                    },
                    {
                        "name": "exit",
                        "instructions": [
                            {"op": "load", "result": "%c", "type": "i64"},
                        ],
                    },
                ],
            }
        ],
        "phis": [{"result": "%x", "incoming": ["%a", "%c"]}],
        "weights": {"entry": 10, "exit": 1},
    }


class IlkernFeatureKernelTests(unittest.TestCase):
    def test_sea_of_nodes_exports_value_edges(self) -> None:
        value = SEA_OF_NODES.run({"data": _module()}, operation="build_sea")["result"]["value"]
        graph = value["sea_of_nodes"]
        self.assertGreaterEqual(len(graph["nodes"]), 5)
        self.assertIn({"from": "%a", "to": "%b", "kind": "value", "value": "%a"}, graph["edges"])

    def test_anf_and_cps_forms_are_constructed(self) -> None:
        anf = ANF_IR.run({"data": _module()}, operation="to_anf")["result"]["value"]["module"]
        self.assertEqual(anf["profile"], "anf")
        self.assertGreaterEqual(len(anf["functions"][0]["lets"]), 4)
        cps = CPS_IR.run({"data": _module()}, operation="to_cps")["result"]["value"]["module"]
        self.assertEqual(cps["profile"], "cps")
        self.assertEqual(cps["calls"][0]["to"], "k_main_exit")

    def test_typed_ir_and_advanced_ssa(self) -> None:
        typed = TYPED_IR.run({"data": _module()}, operation="annotate_types")["result"]["value"]["module"]
        self.assertTrue(typed["typed"])
        self.assertEqual(typed["type_table"]["%c"], "i64")
        memory = ADVANCED_SSA.run({"data": _module()}, operation="build_memory_ssa")["result"]["value"]
        self.assertEqual(memory["module"]["ssa_form"], "memory")
        self.assertEqual([item["op"] for item in memory["module"]["memory_ssa"]], ["store", "load"])
        cssa = ADVANCED_SSA.run({"data": _module()}, operation="build_cssa")["result"]["value"]
        self.assertEqual(len(cssa["module"]["parallel_copies"]), 2)

    def test_backend_suite_wraps_burs_dag_universal_and_rewrites(self) -> None:
        payload = {
            "instructions": [{"opcode": "mul"}, {"opcode": "add"}],
            "target_rules": {"add": {"opcode": "ADD"}, "mul": {"opcode": "MUL"}},
            "tile_grammar": {"add": "ADD"},
            "cost_model": {"ADD": 1},
            "nodes": [{"opcode": "add"}],
        }
        burs = ISEL_SUITE.run({"data": payload}, operation="select_burs")["result"]["value"]
        self.assertEqual(burs["machine_ir"]["status"], "ok")
        dag = ISEL_SUITE.run({"data": payload}, operation="cover_dag")["result"]["value"]
        self.assertEqual(dag["cover"]["status"], "ok")
        universal = ISEL_SUITE.run(
            {
                "data": {
                    "program": {"operations": [{"id": "add", "opcode": "add"}]},
                    "matches": [{"id": "ADD", "covers": ["add"], "cost": 1, "instruction": {"opcode": "ADD"}}],
                }
            },
            operation="select_universal",
        )["result"]["value"]
        self.assertEqual(universal["machine_ir"]["status"], "sat")
        fused = ISEL_SUITE.run(
            {"data": {"instructions": [{"opcode": "mul"}, {"opcode": "add"}], "patterns": {"mul+add": "madd"}}},
            operation="fuse_superinstructions",
        )["result"]["value"]
        self.assertEqual(fused["machine_ir"]["value"]["instructions"][0]["opcode"], "madd")

    def test_perf_profile_and_bindlet_registry(self) -> None:
        profile = PERF_PROFILE.run({"data": _module()}, operation="profile_il")["result"]["value"]
        self.assertEqual(profile["opcodes"]["add"], 1)
        self.assertIn("backend_isel_suite", ILKERN_MODULES)
        bindlet = get_ilkern_bindlet("typed_ir")
        bindlet.configure({"capability": "infer_types"})
        issues = bindlet.execute(AnalysisContext(kind=InputKind.AST_JSON, data=_module()))
        message = json.loads(issues[0].message)
        self.assertEqual(message["typed_values"], 3)

    def test_compute_ir_lowers_to_compute_backend(self) -> None:
        payload = {
            "data": {
                "target": "nvptx",
                "functions": [
                    {"name": "kernel", "blocks": [{"name": "entry", "instructions": [
                        {"op": "thread_id", "result": "%tid"},
                        {"op": "load", "result": "%x", "address_space": "shared"},
                        {"op": "barrier"},
                    ]}]}
                ],
            }
        }
        lowered = COMPUTE_IR.run(payload, operation="lower_simt")["result"]["value"]
        instructions = lowered["module"]["functions"][0]["blocks"][0]["instructions"]
        self.assertEqual(instructions[1]["op"], "ptx.load.workgroup")
        resource = COMPUTE_IR.run({"data": {"compute": {"threads_per_group": [8, 4, 1]}}}, operation="build_resource_model")["result"]["value"]
        self.assertEqual(resource["waves_per_group"], 1)
        bridged = COMPUTE_IR.run(payload, operation="bridge_compute_backend")["result"]["value"]
        self.assertEqual(bridged["backend"]["status"], "ok")
        self.assertIn("compute_compute_ir", ILKERN_MODULES)

    def test_memory_kernels_probe_dommemtk_and_plan_gc(self) -> None:
        heap = {
            "roots": ["a"],
            "objects": [
                {"id": "a", "size": 24, "refs": ["b"], "age": 1},
                {"id": "b", "size": 40, "refs": [], "age": 2},
                {"id": "dead", "size": 16, "refs": []},
            ],
            "heap_size": 256,
        }
        probe = MEMORY_ALLOCATOR_FFI.run({"data": heap}, operation="probe_ffi")["result"]["value"]
        self.assertEqual(probe["ffi"]["backend"], "ctypes")
        self.assertTrue(probe["header_present"])

        sweep = MEMORY_MARK_SWEEP.run({"data": heap}, operation="plan_sweep")["result"]["value"]
        self.assertEqual(sweep["reachable"], ["a", "b"])
        self.assertEqual(sweep["reclaimable_bytes"], 16)

        generations = MEMORY_GENERATIONAL.run(
            {"data": heap, "promotion_age": 2},
            operation="promote_survivors",
        )["result"]["value"]
        self.assertEqual([item["id"] for item in generations["promoted"]], ["a"])

        cards = MEMORY_CARD_TABLE.run(
            {"data": {"heap_size": 1024, "dirty_offsets": [16, 700]}},
            operation="scan_cards",
        )["result"]["value"]
        self.assertEqual(cards["scan_ranges"], [{"start": 0, "end": 512}, {"start": 512, "end": 1024}])
        self.assertIn("memory_allocator_ffi", ILKERN_MODULES)
        self.assertIn("memory_gc_scheduler", ILKERN_MODULES)

    def test_arch_bridge_discovers_and_routes_bekern_arches(self) -> None:
        targets = ARCH_BRIDGE.run({"data": {"target": "loongarch64"}}, operation="list_targets")["result"]["value"]
        modules = {item["module"] for item in targets["targets"]}
        self.assertIn("loongarch64_encoding", modules)
        self.assertIn("loongarch64_lasx", modules)
        plan = ARCH_BRIDGE.run({"data": {"target": "riscv64"}}, operation="plan_target_pipeline")["result"]["value"]
        self.assertGreaterEqual(plan["stage_count"], 3)
        routed = ARCH_BRIDGE.run(
            {"data": {"target": "riscv64", "operation": "encode_rv64i", "instruction": "nop"}},
            operation="route_arch_operation",
        )["result"]["value"]
        self.assertEqual(routed["backend_result"]["status"], "ok")
        self.assertIn("backend_arch_bridge", ILKERN_MODULES)

    def test_frontend_import_kernels_project_fekern_outputs(self) -> None:
        tokens = LEXICAL_IMPORT.run(
            {"data": {"source": "fn main() { return 1; }", "grammar": "domil"}},
            operation="tokenize_source",
        )["result"]["value"]
        self.assertGreater(tokens["token_count"], 5)

        specs = [{"kind": "Function", "fields": [{"name": "name"}, {"name": "body", "many": True, "child": True}]}]
        built = AST_SCHEMA_IMPORT.run(
            {"data": {"specs": specs, "kind": "Function", "values": {"name": "main", "body": []}}},
            operation="build_ast_node",
        )["result"]["value"]
        ast = built["ast"]["value"]
        self.assertEqual(ast["kind"], "Function")

        bindings = SEMANTIC_IMPORT.run({"data": {"ast": ast}}, operation="collect_bindings")["result"]["value"]
        self.assertEqual(bindings["symbol_table"][0]["name"], "main")

        rewritten = REWRITE_IMPORT.run(
            {"data": {"term": {"op": "plus", "operands": ["lhs"]}, "rules": {"plus": "add", "lhs": "%0"}}},
            operation="normalize_terms",
        )["result"]["value"]
        self.assertEqual(rewritten["normalized"]["op"], "add")
        self.assertEqual(rewritten["normalized"]["operands"], ["%0"])

        validation = VALIDATION_IMPORT.run(
            {"data": {"ast": {"kind": "Return", "value": {"kind": "Literal", "value": 1}}}},
            operation="validate_syntax",
        )["result"]["value"]
        self.assertFalse(validation["valid"])
        self.assertIn("frontend_validation_import", ILKERN_MODULES)


if __name__ == "__main__":
    unittest.main()
