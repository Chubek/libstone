import unittest

from archasm.api import assembler
from archasm.native import Error
from archasm.profiles import DirectiveRegistry


class DirectiveSequences(unittest.TestCase):
    def test_order_and_substitution(self):
        a = assembler("AMD64")
        observed = []
        a.registry.register_action("observe", lambda ctx, *args: observed.append(
            (ctx.section, ctx.offset, args)))
        a.registry.load(
            'directive pair layout 2 2 sequence '
            '[["emit_data",[1,"$2"]],["observe",["$args"]],'
            '["emit_data",[2,"$1"]]];')
        self.assertEqual(a.assemble(".pair 12,13", preprocess=False).artifact,
                         b"\x0d\x0c\x00")
        self.assertEqual(observed, [(".text", 1, ("12", "13"))])

    def test_arity_and_substitution_before_callbacks(self):
        a = assembler("AMD64")
        observed = []
        a.registry.register_action("observe", lambda ctx, *args: observed.append(args))
        a.registry.load(
            'directive pair layout 1 2 sequence '
            '[["observe",["$1"]],["emit_data",[1,"$2"]]];')
        for source in (".pair", ".pair 1", ".pair 1,2,3"):
            with self.subTest(source=source), self.assertRaises(Error):
                a.assemble(source, preprocess=False)
        self.assertEqual(observed, [])

    def test_legacy_sequence_sdk_action(self):
        a = assembler("AMD64")
        a.registry.register_action("sequence", lambda ctx, x: ctx.call("emit_data", 1, x))
        a.registry.load('directive old layout 1 1 sequence ["$1"];')
        self.assertEqual(a.assemble(".old 7", preprocess=False).artifact, b"\x07")

    def test_expanded_argument_limit(self):
        registry = DirectiveRegistry(standard=False)
        registry.load('directive many layout 0 4096 sequence [["foo",["$args","$args"]]];')
        with self.assertRaisesRegex(Error, "argument limit"):
            registry.get("many").plan(["1"] * 2049)

    def test_validation_and_atomic_registration(self):
        registry = DirectiveRegistry(standard=False)
        bad = [
            'directive x expand 0 0 sequence [["foo",[]]];',
            'directive x layout 0 0 sequence [["foo"]];',
            'directive x layout 0 0 sequence [["bad-name",[]]];',
            'directive x layout 0 0 sequence [["foo",[["nested"]]]];',
            'directive x layout 0 0 sequence [["structured_instruction",["$1"]]];',
            'directive x layout 0 0 sequence [' + ','.join('["foo",[]]' for _ in range(33)) + '];',
        ]
        for declaration in bad:
            with self.subTest(declaration=declaration), self.assertRaises(Error):
                registry.load('directive valid layout 0 0 foo [];' + declaration)
            self.assertEqual(registry.directives, {})

    def test_action_error_has_source_location(self):
        a = assembler("AMD64")
        a.registry.load(
            'directive padding layout 1 1 sequence '
            '[["emit_data",[1,0]],["align",["$1"]]];')
        with self.assertRaisesRegex(Error, "sample.asm:1:"):
            a.assemble(".padding 3", name="sample.asm", preprocess=False)


if __name__ == "__main__":
    unittest.main()
