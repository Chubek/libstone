from __future__ import annotations

import importlib
import pkgutil
import unittest

import domainlet.bekern as bekern
from domainlet.bekern import parse_kernel_argv
from domainlet.bekern.arch._arch_specs import ARCH_SPECS, get_arch_spec
from domainlet.bekern.arch.riscv64_encoding import KERNEL as RISCV_ENCODING
from domainlet.bekern.codegen.frame_lowering import KERNEL as FRAME_LOWERING
from domainlet.bekern.isel.instruction_selection import KERNEL as INSTRUCTION_SELECTION
from domainlet.bekern.isel.universal import solve_universal
from domainlet.bekern.layout.block_placement import KERNEL as BLOCK_PLACEMENT
from domainlet.bekern.regalloc.graph_coloring import KERNEL as GRAPH_COLORING
from domainlet.bekern.regalloc.linear_scan import KERNEL as LINEAR_SCAN
from domainlet.bekern.regalloc.live_interval import KERNEL as LIVE_INTERVAL
from domainlet.bekern.schedule.list_scheduling import KERNEL as LIST_SCHEDULING


def _payload() -> dict:
    return {
        "instructions": [
            {"opcode": "const", "args": ["v0", 1], "defs": ["v0"]},
            {"opcode": "add", "args": ["v1", "v0", 2], "defs": ["v1"], "uses": ["v0"]},
            {"opcode": "branch", "args": ["exit"]},
        ],
        "simd_ops": [{"opcode": "add"}],
        "blocks": [
            {"name": "entry", "successors": ["exit"], "frequency": 1.0},
            {"name": "exit", "successors": [], "frequency": 0.1},
            {"name": "dead", "successors": [], "frequency": 0.0},
        ],
        "entry": "entry",
        "args": list("abcdefghi"),
        "values": [1, 2],
        "patterns": {"add": {"opcode": "ADD"}},
        "target_rules": {"add": "ADD"},
        "tile_grammar": {"add": "ADD"},
        "cost_model": {"ADD": 1},
        "nodes": [{"opcode": "add"}],
        "left": {"start": 0, "end": 2},
        "right": {"start": 2, "end": 3},
        "intervals": [{"name": "v0", "start": 0, "end": 2, "uses": [1]}],
        "live_ranges": [{"name": "v0", "start": 0, "end": 2, "uses": [1], "loop_depth": 1}],
        "copy_set": [("v0", "v1")],
        "cost_vector": {"v0": {"r0": 1, "spill": 10}},
        "slots": ["v0"],
        "split_points": [1],
        "calls": [1],
        "fields": [{"value": 1, "shift": 0, "width": 1}],
        "sections": [],
        "relocations": [],
        "jumps": [],
        "target_constraints": {"max_immediate": 10},
        "vector_width": 128,
        "registers": ["r0", "r1"],
        "target": "callee",
    }


class KernelContractTests(unittest.TestCase):
    def test_every_advertised_operation_has_an_implementation(self) -> None:
        operation_count = 0
        for info in pkgutil.walk_packages(bekern.__path__, f"{bekern.__name__}."):
            if ".tests" in info.name:
                continue
            module = importlib.import_module(info.name)
            kernel = getattr(module, "KERNEL", None)
            if kernel is None:
                continue
            for operation in kernel.operations:
                operation_count += 1
                result = kernel.run(_payload(), operation=operation)["result"]
                messages = [diagnostic["message"] for diagnostic in result["diagnostics"]]
                self.assertFalse(
                    any("no implementation" in message for message in messages),
                    f"{kernel.name}.{operation} is not implemented",
                )
        self.assertEqual(operation_count, 503)

    def test_unknown_operation_is_rejected(self) -> None:
        result = LIVE_INTERVAL.run({}, operation="unknown")["result"]
        self.assertEqual(result["status"], "error")
        self.assertEqual(result["diagnostics"][0]["code"], "unsupported-operation")

    def test_results_do_not_alias_payload_or_metadata(self) -> None:
        payload = {"instructions": [{"opcode": "add"}]}
        result = INSTRUCTION_SELECTION.run(payload, operation="select_instructions")
        result["payload"]["instructions"][0]["opcode"] = "mutated"
        self.assertEqual(payload["instructions"][0]["opcode"], "add")
        advertisement = INSTRUCTION_SELECTION.advertisement
        advertisement["metadata"]["category"] = "mutated"
        self.assertEqual(INSTRUCTION_SELECTION.category, "isel")

    def test_executor_arguments_select_an_operation(self) -> None:
        payload, options = parse_kernel_argv(
            ['{"instructions":[{"opcode":"add"}]}', "operation=compute_intervals"]
        )
        self.assertEqual(payload["instructions"][0]["opcode"], "add")
        self.assertEqual(options, {"operation": "compute_intervals"})


class AlgorithmTests(unittest.TestCase):
    def test_universal_instruction_selection_prefers_fused_match(self) -> None:
        program = {
            "operations": [
                {"id": "mul", "opcode": "mul", "block": "entry"},
                {"id": "add", "opcode": "add", "block": "entry"},
            ],
            "blocks": [{"id": "entry", "frequency": 1}],
        }
        matches = [
            {"id": "mul_i", "covers": ["mul"], "cost": 2, "instruction": {"opcode": "MUL"}},
            {"id": "add_i", "covers": ["add"], "cost": 2, "instruction": {"opcode": "ADD"}},
            {
                "id": "madd_i",
                "covers": ["mul", "add"],
                "cost": 1,
                "instruction": {"opcode": "MADD"},
            },
        ]
        result = solve_universal(program, matches)
        self.assertEqual(result["status"], "sat")
        self.assertEqual(result["selected_matches"], ["madd_i"])
        self.assertEqual(result["instructions"][0]["opcode"], "MADD")

    def test_universal_instruction_selection_enforces_producer_implication(self) -> None:
        program = {
            "operations": [{"id": "root", "opcode": "root", "block": "entry"}],
            "blocks": [{"id": "entry"}],
        }
        matches = [
            {
                "id": "root_i",
                "covers": ["root"],
                "requires": [["missing_producer"]],
                "cost": 1,
            },
        ]
        result = solve_universal(program, matches)
        self.assertEqual(result["status"], "unsat")

    def test_universal_instruction_selection_reports_missing_cover(self) -> None:
        program = {"operations": [{"id": "x", "opcode": "x"}]}
        with self.assertRaises(ValueError):
            solve_universal(program, [{"id": "other", "covers": ["missing"]}])

    def test_live_intervals_track_definitions_and_uses(self) -> None:
        result = LIVE_INTERVAL.run(_payload(), operation="compute_intervals")["result"]["value"]
        intervals = {item["name"]: item for item in result["intervals"]}
        self.assertEqual((intervals["v0"]["start"], intervals["v0"]["end"]), (0, 1))
        self.assertEqual(intervals["v0"]["uses"], [1])

    def test_linear_scan_spills_when_registers_are_exhausted(self) -> None:
        payload = {
            "live_ranges": [
                {"name": "a", "start": 0, "end": 3},
                {"name": "b", "start": 1, "end": 2},
            ],
            "registers": ["r0"],
        }
        value = LINEAR_SCAN.run(payload, operation="scan_allocate")["result"]["value"]
        self.assertEqual(value["assignment"], {"a": "r0"})
        self.assertEqual(value["spills"], ["b"])

    def test_graph_coloring_respects_interference(self) -> None:
        payload = {
            "live_ranges": [
                {"name": "a", "start": 0, "end": 2},
                {"name": "b", "start": 1, "end": 3},
                {"name": "c", "start": 3, "end": 4},
            ],
            "registers": ["r0", "r1"],
        }
        value = GRAPH_COLORING.run(payload, operation="color_graph")["result"]["value"]
        self.assertNotEqual(value["assignment"]["a"], value["assignment"]["b"])
        self.assertNotEqual(value["assignment"]["b"], value["assignment"]["c"])

    def test_scheduler_preserves_data_dependencies(self) -> None:
        value = LIST_SCHEDULING.run(_payload(), operation="schedule_dag")["result"]["value"]
        self.assertLess(value["order"].index(0), value["order"].index(1))

    def test_fixed_width_encoding(self) -> None:
        value = RISCV_ENCODING.run({"values": [0x11223344]}, operation="encode_rv64i")["result"]["value"]
        self.assertEqual(value["bytes"], [0x44, 0x33, 0x22, 0x11])

    def test_frame_layout_is_aligned(self) -> None:
        value = FRAME_LOWERING.run(
            {"slots": ["a", "b", "c"], "slot_size": 8, "stack_alignment": 16},
            operation="compute_frame_size",
        )["result"]["value"]
        self.assertEqual(value["size"], 32)

    def test_block_placement_prefers_cfg_successor(self) -> None:
        value = BLOCK_PLACEMENT.run(_payload(), operation="reorder_basic_blocks")["result"]["value"]
        self.assertEqual([block["name"] for block in value["blocks"][:2]], ["entry", "exit"])


class ArchitectureTests(unittest.TestCase):
    def test_architecture_specs_are_defensively_copied(self) -> None:
        spec = get_arch_spec("arm64")
        spec["abi"]["args"].clear()
        self.assertEqual(len(ARCH_SPECS["aarch64"]["abi"]["args"]), 8)

    def test_aarch64_callee_saved_registers_are_present(self) -> None:
        self.assertEqual(
            ARCH_SPECS["aarch64"]["abi"]["callee_saved"],
            [f"x{index}" for index in range(19, 30)],
        )
        self.assertNotIn("C", ARCH_SPECS["aarch64"]["extensions"])


if __name__ == "__main__":
    unittest.main()
