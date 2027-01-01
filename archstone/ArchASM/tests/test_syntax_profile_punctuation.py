import json
import unittest

from archasm.api import assembler, target
from archasm.assembler import Assembler
from archasm.native import Error, Native
from archasm.profiles import SyntaxProfile


class SyntaxProfilePunctuationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.native = Native()
        cls.db = target("RISCV64IM")

    def profile(self, options, forms):
        source = 'profile custom RISCV64IM ' + json.dumps(options) + ';\n'
        for mnemonic, tokens, render in forms:
            source += 'form ' + mnemonic + ' ' + json.dumps(
                {"tokens": tokens, "render": render}) + ';\n'
        return SyntaxProfile(source, self.db, self.native)

    def options(self, **extra):
        return {"register_prefix": "", "immediate_prefix": "",
                "fallback": False, **extra}

    def test_addressing_tokens_and_assembly(self):
        profile = self.profile(self.options(punctuation=["+", "-"]), [
            ("addi", ["REG", ",", "[", "REG", "+", "IMM", "]"],
             "addi $1,$4,$6"),
            ("addi", ["REG", ",", "[", "REG", "-", "IMM", "]"],
             "addi $1,$4,-$6"),
        ])
        self.assertEqual(profile.normalize("addi x1,[x2+3]"), "addi x1,x2,3")
        self.assertEqual(profile.normalize("addi x1, [ x2 - 3 ]"), "addi x1,x2,-3")
        engine = Assembler(self.db, native=self.native, syntax=profile)
        canonical = assembler("RISCV64IM", native=self.native)
        for source, expected in (("addi x1,[x2+3]", "addi x1,x2,3"),
                                 ("addi x1,[x2-3]", "addi x1,x2,-3")):
            self.assertEqual(engine.assemble(source).artifact,
                             canonical.assemble(expected).artifact)
        with self.assertRaises(Error):
            engine.assemble("addi x99,[x2+3]")
        with self.assertRaises(Error):
            profile.normalize("addi x1,[x2*3]")

    def test_legacy_and_opt_in_tokenization(self):
        forms = [("custom", ["left+right"], "addi x1,x2,3")]
        legacy = self.profile(self.options(), forms)
        self.assertEqual(legacy.normalize("custom left+right"), "addi x1,x2,3")
        changed = self.profile(self.options(punctuation=["+"]), forms)
        with self.assertRaises(Error):
            changed.normalize("custom left+right")
        fallback = self.profile(self.options(punctuation=["+"], fallback=True), forms)
        self.assertEqual(fallback.normalize("custom left+right"), "custom left+right")

    def test_modifiers_and_prefixes(self):
        profile = self.profile(
            self.options(register_prefix="%", immediate_prefix="#",
                         punctuation=["{", "}", "!"]),
            [("custom", ["!", "{", "REG", "}", ",", "IMM"], "addi $3,$3,$6")])
        self.assertEqual(profile.normalize("custom !{%x1},#7"), "addi x1,x1,7")
        with self.assertRaises(Error):
            profile.normalize("custom !{x1},#7")

    def test_invalid_punctuation(self):
        for punctuation in ("+", None, [1], ["++"], ["+" , "+"],
                            ["%"], [";"], [" "], ["a"], ["["]):
            with self.subTest(punctuation=punctuation), self.assertRaises(Error):
                self.profile(self.options(punctuation=punctuation), [])
        with self.assertRaises(Error):
            self.profile(self.options(unknown=[]), [])


if __name__ == "__main__":
    unittest.main()
