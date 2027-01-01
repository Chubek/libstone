"""ArchHASM nested structure lowering, using the generated parser."""
import os
import unittest

from archasm.api import assembler, assemble_highlevel
from archasm.highlevel import lower_highlevel
from archasm.native import Error


@unittest.skipUnless(os.environ.get("ARCHASM_HASM_PARSER"), "LLSynth parser not built")
class NestedStructureTests(unittest.TestCase):
    def test_forward_nested_layout_and_field_paths(self):
        source = """
        type Outer { prefix:u8; items:Middle[2]; }
        type Middle { tag:u16; leaf:Inner; }
        type Inner { a:u8; value:u32; }
        """
        a = assembler("AMD64")
        lowered = lower_highlevel(source, word_bits=64)
        result = a.assemble(lowered + """
        .data
        .long Outer.items.leaf.value
        .long Outer.items.leaf.value + Middle.size
        """)
        outer = result.structures["Outer"]
        self.assertEqual((outer.size, outer.alignment), (28, 4))
        self.assertEqual(outer.fields["items"]["count"], 2)
        self.assertEqual(outer.fields["items"]["offset"], 4)
        self.assertEqual(result.structures["Middle"].size, 12)
        section = next(s for s in result.sections if s.name == ".data")
        self.assertEqual(section.data, bytes.fromhex("0c00000018000000"))

    def test_pointer_size_uses_target_layout(self):
        source = "type Outer { b:u8; item:Inner; } type Inner { p:ptr; x:u8; }"
        for target, bits, expected_size, expected_offset in (
            ("AMD64", 64, 24, 16),
            ("RISCV32", 32, 12, 8),
        ):
            with self.subTest(target=target):
                a = assembler(target)
                lowered = lower_highlevel(source, word_bits=bits)
                result = a.assemble(lowered + ".data\n.long Outer.item.x\n")
                self.assertEqual(result.structures["Outer"].size, expected_size)
                section = next(s for s in result.sections if s.name == ".data")
                self.assertEqual(section.data, expected_offset.to_bytes(4, "little"))

    def test_reject_cycles_unknown_types_and_duplicates(self):
        a = assembler("AMD64")
        for source in (
            "type A { x:A; }",
            "type A { x:B; } type B { x:A; }",
            "type A { x:Missing; }",
            "type A { x:u8; } type A { y:u8; }",
            "type A { x:u8; x:u16; }",
        ):
            with self.subTest(source=source), self.assertRaises(Error):
                assemble_highlevel(a, source)

    def test_existing_backward_nested_declarations(self):
        source = "type Inner { x:u16; } type Outer { a:u8; child:Inner; }"
        a = assembler("AMD64")
        result = a.assemble(lower_highlevel(source) + ".data\n.long Outer.child.x\n")
        self.assertEqual(result.structures["Outer"].size, 4)
        section = next(s for s in result.sections if s.name == ".data")
        self.assertEqual(section.data, bytes.fromhex("02000000"))

    def test_typed_offset_statements(self):
        source = """
        type Outer { prefix:u8; items:Inner[2]; }
        type Inner { x:u8; y:u32; }
        offset u8 "Outer.items.y";
        offset i16 "Outer.items.x";
        """
        result = assemble_highlevel(assembler("AMD64"), source)
        self.assertEqual(result.artifact, bytes.fromhex("080400"))
        for bad in (
            'type A { x:u8; } offset u8 "A.missing";',
            'offset u8 "A.x"; type A { x:u8; }',
            'type A { x:u8; } offset nope "A.x";',
            'type A { pad:u8[128]; x:u8; } offset i8 "A.x";',
            'type A { pad:u8[256]; x:u8; } offset u8 "A.x";',
            'type A { x:u8; } offset u8 "A.x + 1";',
        ):
            with self.subTest(source=bad), self.assertRaises(Error):
                assemble_highlevel(assembler("AMD64"), bad)

    def test_nesting_limit_in_both_declaration_orders(self):
        names = [f"T{i}" for i in range(66)]
        declarations = [f"type {a} {{ f:{b}; }}" for a, b in zip(names, names[1:])]
        declarations.append(f"type {names[-1]} {{ f:u8; }}")
        for rows in (declarations, list(reversed(declarations))):
            with self.subTest(first=rows[0]), self.assertRaises(Error):
                lower_highlevel(" ".join(rows))


if __name__ == "__main__":
    unittest.main()
