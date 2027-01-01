"""Deterministic model-based checks for native macro expansion."""

import random
import unittest

from archasm.expand import Expander
from archasm.native import Error
from archasm.profiles import DirectiveRegistry


class MacroVerificationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.registry = DirectiveRegistry()

    def expand(self, source):
        return Expander(self.registry, {}).expand(source, "macro-test.asm")

    def test_seeded_nested_expansions_match_explicit_model(self):
        rng = random.Random  # A separate, reproducible stream for each case.
        definitions = r"""
.macro leaf x,y
%%loop:
.byte \x,\y
.long %%loop-%%loop
.endmacro
.macro outer a,b
!leaf \a,\b
!leaf \b,\a
.endmacro
"""
        for seed in range(32):
            randomizer = rng(seed)
            calls = []
            expected = []
            leaf_traces = []
            serial = 0
            for _ in range(randomizer.randint(1, 25)):
                a, b = randomizer.randrange(256), randomizer.randrange(256)
                nested = bool(randomizer.getrandbits(1))
                calls.append(f"!{'outer' if nested else 'leaf'} {a},{b}")
                pairs = [(a, b), (b, a)] if nested else [(a, b)]
                for x, y in pairs:
                    serial += 1
                    label = f"__aa_{serial}_loop"
                    expected.extend((f"{label}:", f".byte {x},{y}",
                                     f".long {label}-{label}"))
                    leaf_traces.extend([2 if nested else 1] * 3)
            with self.subTest(seed=seed):
                result = self.expand(definitions + "\n".join(calls))
                self.assertEqual([row.text for row in result], expected)
                self.assertEqual([len(row.trace) for row in result], leaf_traces)
                self.assertTrue(all(row.file == "macro-test.asm" for row in result))
                for row, depth in zip(result, leaf_traces):
                    self.assertIn("leaf at macro-test.asm:", row.trace[-1])
                    if depth == 2:
                        self.assertIn("outer at macro-test.asm:", row.trace[0])

    def test_independent_expansions_restart_hygiene_counter(self):
        source = ".macro m\n%%local:\n.long %%local-%%local\n.endmacro\n!m\n!m"
        first = self.expand(source)
        second = self.expand(source)
        self.assertEqual([row.text for row in first], [row.text for row in second])
        self.assertEqual([row.text for row in first], [
            "__aa_1_local:", ".long __aa_1_local-__aa_1_local",
            "__aa_2_local:", ".long __aa_2_local-__aa_2_local",
        ])

    def test_invalid_macros_fail_closed(self):
        cases = [
            (".macro m a,b\n.byte \\a\n.endmacro\n!m 1", "macro argument count"),
            (".macro m a\n.byte \\a\n.endmacro\n!m 1,2", "macro argument count"),
            (".macro m a,a\n.endmacro", "invalid/duplicate macro definition"),
            (".macro m\n.byte 1", "unterminated macro/template"),
            ("!missing 1", "unknown macro"),
            (".macro m\n!m\n.endmacro\n!m", "macro recursion depth"),
        ]
        for source, message in cases:
            with self.subTest(source=source), self.assertRaisesRegex(Error, message):
                self.expand(source)


if __name__ == "__main__":
    unittest.main()
