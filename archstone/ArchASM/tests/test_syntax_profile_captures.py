import unittest

from archasm.api import assembler, target
from archasm.native import Error, Native
from archasm.profiles import SyntaxProfile


class SyntaxCaptureTests(unittest.TestCase):
    def test_literal_spelling_cannot_impersonate_a_checked_capture(self):
        profile = SyntaxProfile("""
            profile strict RISCV64IM {"register_prefix":"%","immediate_prefix":"$","fallback":false};
            form discard {"tokens":["REG",",","IMM"],"render":"addi x0,x0,0"};
        """, target("RISCV64IM"), Native())
        self.assertEqual(profile.normalize("discard %sp,$-4"), "addi x0,x0,0")
        for line in ("discard REG,$-4", "discard %sp,IMM", "discard %x32,$-4", "discard %x999,$-4"):
            with self.subTest(line=line), self.assertRaises(Error):
                profile.normalize(line)

    def test_shipped_riscv64im_aliases_use_canonical_encodings(self):
        a = assembler("RISCV64IM", syntax="riscv64im-gas")
        canonical = assembler("RISCV64IM")
        result = a.assemble("nop\nmv a0,s1\nnot x2,x3\nneg x4,x5\naddi a1,a2,4")
        expected = canonical.assemble("addi x0,x0,0\naddi a0,s1,0\nxori x2,x3,-1\nsub x4,x0,x5\naddi a1,a2,4")
        self.assertEqual(result.artifact, expected.artifact)
        with self.assertRaises(Error):
            a.assemble("mv x32,x0")


if __name__ == "__main__":
    unittest.main()
