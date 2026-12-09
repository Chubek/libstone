from __future__ import annotations

from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "src"))

from domsleigh.pcode_ast import parse_statements
from domsleigh.pdp import PcodeVM, ProcessorState
from domsleigh.request import RequestBuilder
from domsleigh.richspec import load_richspec
from domsleigh.slaspec_parser import SlaspecGroup
from domsleigh.sleigh import Items, Processors, load_processor


class DomSleighSurfaceTests(unittest.TestCase):
    def test_richspec_ignores_comment_brackets(self) -> None:
        source = """
# Comment containing ['quoted', 'brackets'] must not become syntax.
define endian = little;
define alignment = 1;
define token instr (8) op=(0,7);
:nop is op=0 { local tmp:1; tmp = 1; export tmp; }
"""
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "mini.slaspec"
            path.write_text(source, encoding="utf-8")
            spec = load_richspec(path)
        self.assertEqual(spec.endian, "little")
        self.assertEqual(len(spec.constructors), 1)
        self.assertEqual(spec.constructors[0].mnemonic, "nop")

    def test_pcode_vm_executes_arithmetic_assignment(self) -> None:
        body = SlaspecGroup(
            "brace",
            ("local", "tmp", ":", "4", ";", "tmp", "=", "r0", "+", "5", ";", "r1", "=", "tmp", ";"),
        )
        state = ProcessorState(registers={"r0": 37})
        PcodeVM(state=state).execute(parse_statements(body))
        self.assertEqual(state.locals["tmp"], 42)
        self.assertEqual(state.registers["r1"], 42)

    def test_bpf_request_surfaces_pcps_and_pdps(self) -> None:
        bundle = load_processor(Processors.BPF)
        self.assertTrue(bundle.control_plane().registers)
        self.assertTrue(bundle.data_plane().constructors)

        result = (
            RequestBuilder(Processors.BPF)
            .add_output_item(Items.MNEMONIC)
            .add_output_item(Items.OPCODE)
            .run()
        )
        self.assertIn("mnemonic", result.data)
        self.assertIn("opcode", result.data)
        self.assertTrue(result.data["opcode"])


if __name__ == "__main__":
    unittest.main()
