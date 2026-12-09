from __future__ import annotations
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "src"))

from domsleigh.pcode_ast import Assign, BinOp, Ident, IntLit, LocalDecl, Return
from domsleigh.pcode_ir import IRContext, Opcode, IRType, lower_pcode, parse_ir


class PcodeIRTests(unittest.TestCase):
    def test_programmatic_ssa(self):
        with IRContext() as ctx:
            module = ctx.new_module("arith")
            fn = module.function("add", params=[ctx.types.u64, ctx.types.u64], result=ctx.types.u64)
            bb = fn.entry()
            result = bb.add(fn.args[0], fn.args[1])
            bb.ret(result)
            module.verify()
            text = str(module)
            self.assertIn("add<u64>", text)
            self.assertIn("ret %2", text)

    def test_lower_sleigh_ast(self):
        with IRContext() as ctx:
            fn = lower_pcode([
                LocalDecl("tmp", 8),
                Assign(Ident("tmp"), BinOp("+", IntLit(12), IntLit(111))),
                Assign(Ident("r0"), Ident("tmp")),
                Return(None),
            ], context=ctx, name="lowered")
            fn.module.verify()
            ops = [i.opcode for i in fn.entry().instructions]
            self.assertIn(Opcode.ADD, ops)
            self.assertIn(Opcode.WRITE, ops)

    def test_syntax(self):
        module = parse_ir('''
        module arith {
          fn @add(%0: u64, %1: u64) -> u64 {
          entry:
            %2 = add %0, %1;
            ret %2;
          }
        }
        ''')
        module.verify()
        self.assertEqual(module.functions[0].name, "add")
        self.assertEqual(module.functions[0].entry().instructions[0].opcode, Opcode.ADD)


if __name__ == "__main__":
    unittest.main()
