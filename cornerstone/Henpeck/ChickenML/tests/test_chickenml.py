#!/usr/bin/env python3
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import chickenml as ml

p=argparse.ArgumentParser()
p.add_argument("--parser",type=Path,required=True)
p.add_argument("--replay",type=Path,required=True)
p.add_argument("--fixture",type=Path,required=True)
args=p.parse_args()


class ChickenMLTest(unittest.TestCase):
    def run_ml(self,code,**kw): return ml.run(code.encode(),args.parser,**kw)[0]

    def test_examples(self):
        examples=Path(ml.__file__).parent/"examples"
        result,ty=ml.run((examples/"metalanguage.sml").read_bytes(),args.parser)
        self.assertEqual(result,(12,True,"Henpeck"))
        self.assertIn("int",ty)
        plan,_=ml.run((examples/"tactics.sml").read_bytes(),args.parser,goal=ml.Goal("imp",0,""))
        self.assertEqual(plan.op,"thenAll")

    def test_precedence_and_let(self):
        self.assertEqual(self.run_ml("val main = let val x = 1 + 2 * 3 in x div 2 end"),3)
        self.assertEqual(self.run_ml("val main = 1 :: 2 :: nil").items,(1,2))
        self.assertEqual(self.run_ml("val main = op + (2,3)"),5)
        self.assertEqual(self.run_ml("val main = if false andalso (1 div 0 = 0) then 0 else 1"),1)

    def test_closures_currying_recursion(self):
        self.assertEqual(self.run_ml("val x = 1; fun f y z = x + y + z; val x = 100; val add2 = f 2; val main = add2 3"),6)
        self.assertEqual(self.run_ml("fun even 0 = true | even n = odd (n-1) and odd 0 = false | odd n = even(n-1); val main = odd 9"),True)
        self.assertEqual(self.run_ml("fun fact 0 = 1 | fact n = n * fact (n-1); val main = fact 10"),3628800)

    def test_values_patterns_and_type(self):
        self.assertEqual(self.run_ml("val id = fn x => x; val (a,b) = (id 1,id true); val main = case [a,2] of x::xs => x | [] => 0"),1)
        self.assertEqual(self.run_ml("val main : int = 3"),3)
        self.assertEqual(self.run_ml("val main = (fn x => x)(\"abc\\n\")"),"abc\n")
        self.assertTrue(self.run_ml("val same = fn x => x=x; val main = same [1,2] andalso same (true,\"x\")"))

    def test_invalid_or_unsupported(self):
        invalid=["val main = if true then 1 else false", "val main = (fn x => x x)",
                 "val main = (fn x => x) = (fn y => y)", "val main = [1,true]", "val main = unbound",
                 "val main : bool = 1", "val main = (fn (x,x) => x) (1,1)", "val main = 1 div 0",
                 "val main = 9223372036854775807 + 1", "val main = case [] of x::xs => 1",
                 "val main = ref 1", "structure Main = struct val x = 1 end", "val main = 1.0",
                 "val main = let val x = 1 in", "val main = raise Fail \"bad\"", "infix 6 ++; val main = 1"]
        for code in invalid:
            with self.subTest(code=code), self.assertRaises(ml.Error): self.run_ml(code)

    def test_resource_limits(self):
        with self.assertRaises(ml.Error): self.run_ml("fun loop x = loop x; val main = loop 0",fuel=100)
        with self.assertRaises(ml.Error): self.run_ml("val main = Henpeck.repeat(1000,Henpeck.auto)")
        with self.assertRaises(ml.Error): self.run_ml("val main = false",goal=ml.Goal("imp",0,""))
        with self.assertRaises(ml.Error): ml.decode_tree(b"SHIBA30-TREE/1\nAST\nN\tfoo\t0\t0\t-\t0\nR\t0\n",b"")

    def test_native_proof_replay(self):
        with tempfile.TemporaryDirectory() as tmp:
            d=Path(tmp)
            subprocess.run([str(args.fixture.resolve()),tmp],check=True)
            script=(Path(ml.__file__).parent/"examples/tactics.sml").read_bytes()
            cert=ml.prove(script,d/"theory.fst",d/"good.fsg",args.replay,args.parser)
            self.assertTrue(cert.startswith(b"FSP1;"))
            (d/"out.fsp").write_bytes(cert)
            subprocess.run([str(args.fixture.resolve()),str(d/"out.fsp"),"check"],check=True)
            with self.assertRaises(ml.Error): ml.prove(script,d/"theory.fst",d/"bad.fsg",args.replay,args.parser)
            with self.assertRaises(ml.Error): ml.prove(b"val main = Henpeck.noop",d/"theory.fst",d/"good.fsg",args.replay,args.parser)
            source=d/"extension.sml"; source.write_bytes(script)
            output=subprocess.check_output([sys.executable,ml.__file__,str(source),"--parser",str(args.parser.resolve()),"--prove","--theory",str(d/"theory.fst"),"--goal-file",str(d/"good.fsg"),"--replay",str(args.replay.resolve())])
            self.assertEqual(output,cert)


if __name__=="__main__": unittest.main(argv=[sys.argv[0]],verbosity=2)
