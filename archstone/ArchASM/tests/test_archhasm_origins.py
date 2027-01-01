import json
import os
import unittest

from archasm.api import assemble_highlevel, assembler
from archasm.__main__ import listing_line
from archasm.native import Error


@unittest.skipUnless(os.environ.get("ARCHASM_HASM_PARSER"), "LLSynth parser not built")
class ArchHASMOriginTests(unittest.TestCase):
    def setUp(self):
        self.a = assembler("AMD64")

    def test_structured_operations_and_repeated_statement_locations(self):
        op = json.dumps(json.dumps({"dst": 0, "src": 3}))
        source = f'routine f {{\n  insn MOV {op};\n  repeat 2 {{ insn "not rax"; }}\n}}\n'
        result = assemble_highlevel(self.a, source, name="example.hasm", format="elf", debug=True)
        rows = [r for r in result.listing if r["record"]]
        self.assertEqual([r["bytes"] for r in rows], ["4889d8", "48f7d0", "48f7d0"])
        self.assertEqual([r["origin"] for r in rows], [
            {"file": "example.hasm", "line": 2, "column": 3},
            {"file": "example.hasm", "line": 3, "column": 14},
            {"file": "example.hasm", "line": 3, "column": 14},
        ])
        self.assertEqual(rows[1]["file"], "example.hasm:lowered")
        self.assertNotEqual(rows[1]["line"], rows[2]["line"])
        self.assertIn("example.hasm:3:14", listing_line(rows[1]))
        self.assertIn(b"example.hasm\0", next(s.data for s in result.sections if s.name == ".debug_line"))

    def test_structured_operations_still_use_target_admission(self):
        for op, operands in (("INVALID", {"dst": 0}), ("NOT", {"dst": 99}), ("NOT", {"wrong": 0})):
            text = json.dumps(json.dumps(operands))
            with self.subTest(op=op, operands=operands), self.assertRaisesRegex(Error, "bad.hasm:2:3"):
                assemble_highlevel(self.a, f"routine f {{\n  insn {op} {text};\n}}", name="bad.hasm")
        with self.assertRaisesRegex(Error, "JSON object"):
            assemble_highlevel(self.a, 'insn NOT "[]";')
        result = assemble_highlevel(assembler("SPIRV"), 'insn OpReturn "{}";', format="tir")
        self.assertEqual(list(result.records), [{"op": "OpReturn", "operands": {}}])

    def test_transformed_qmr_coordinates_identify_rendered_input(self):
        source = '{%- if true then -%}\ninsn "not rax";\n{%- end -%}'
        result = assemble_highlevel(self.a, source, name="template.hasm")
        self.assertEqual(result.listing[0]["origin"],
                         {"file": "template.hasm:rendered", "line": 1, "column": 1})


if __name__ == "__main__":
    unittest.main()
