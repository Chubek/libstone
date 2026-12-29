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
STDLIB = Path(ml.__file__).resolve().parents[1] / "Stdlib"


class ChickenMLTest(unittest.TestCase):
    def run_ml(self,code,**kw): return ml.run(code.encode(),args.parser,**kw)[0]

    def test_examples(self):
        examples=Path(ml.__file__).parent/"examples"
        result,ty=ml.run((examples/"metalanguage.sml").read_bytes(),args.parser)
        self.assertEqual(result,(12,True,"Henpeck"))
        self.assertIn("int",ty)
        plan,_=ml.run((examples/"tactics.sml").read_bytes(),args.parser,goal=ml.Goal("imp",0,""))
        self.assertEqual(plan.op,"thenAll")
        source=(examples/"filter.sml").read_bytes()
        text,_=ml.run(source,args.parser,filter_text="Proof ⊢ café")
        self.assertEqual(text,"ChickenML proof report:\nProof ⊢ café")
        self.assertEqual(ml.run(source,args.parser,filter_text=text)[0],text)

    def test_tactic_recipes(self):
        source = (STDLIB / "ChickenTactics.sml").read_bytes()
        plan, _ = ml.run(source, args.parser, goal=ml.Goal("forall", 0, ""))
        wire = ml.plan_wire(plan)
        self.assertIn("\nthenPair\nsplit\n", wire)
        self.assertIn("\ncases\n", wire)
        self.assertIn("\ncomplete\n", wire)

        # Another vocabulary can reuse the same compiler, including its
        # constructor patterns and a shadowing user-selected entry.
        recipe = b"""
        datatype action = InjectLeft | InjectRight
        fun lowerAction InjectLeft = Henpeck.left
          | lowerAction InjectRight = Henpeck.right
        val main = compileRecipe lowerAction (SplitWith (Step InjectLeft, Step InjectRight))
        """
        plan, _ = ml.run(source + recipe, args.parser, goal=ml.Goal("and", 1, ""))
        self.assertEqual(ml.plan_wire(plan), "CHICKENML-PLAN/1\nthenPair\nsplit\nleft\nright\n")
        for expression, message in (
            (b"compileRecipe (fn x => x) (Step 1)", "ML type mismatch"),
            (b"introduceUpTo 257", "repeat count out of range"),
            (b"splitSearch 200 closeLeaf", "resource limit"),
        ):
            with self.subTest(expression=expression), self.assertRaisesRegex(ml.Error, message):
                ml.run(source + b"\nval main = " + expression, args.parser, goal=ml.Goal("and", 1, ""))

    def test_presentation_utilities(self):
        source = (STDLIB / "ChickenPresentation.sml").read_bytes()
        for text, block in (
            ("", "```\n```\n"),
            ("⊢ café", "```\n⊢ café\n```\n"),
            ("a\r\n\r\n```\n``````\n", "````````````\na\r\n\r\n```\n``````\n````````````\n"),
        ):
            with self.subTest(text=text):
                result, _ = ml.run(source, args.parser, filter_text=text)
                self.assertEqual(result, "## Proof\n\n" + block)
        long_text = "é" * 78 + "⊢🙂z"
        result, _ = ml.run(source, args.parser, entry="proofPreview", filter_text=long_text)
        self.assertEqual(result, "é" * 78 + "⊢…")
        unchanged = long_text[:-1]
        self.assertEqual(ml.run(source, args.parser, entry="proofPreview", filter_text=unchanged)[0], unchanged)
        self.assertEqual(ml.run(source + b"\nval main = preview 0", args.parser, filter_text="⊢")[0], "")
        with self.assertRaisesRegex(ml.Error, "resource limit"):
            ml.run(source, args.parser, filter_text="`" * 10000, fuel=1000)

    def test_precedence_and_let(self):
        self.assertEqual(self.run_ml("val main = let val x = 1 + 2 * 3 in x div 2 end"),3)
        self.assertEqual(self.run_ml("val main = 1 :: 2 :: nil").items,(1,2))
        self.assertEqual(self.run_ml("val main = op + (2,3)"),5)
        self.assertEqual(self.run_ml("val main = if false andalso (1 div 0 = 0) then 0 else 1"),1)
        self.assertEqual(self.run_ml('val main = let in 1; true; "done" end'),"done")
        with self.assertRaisesRegex(ml.Error,"division by zero"):
            self.run_ml("val main = (1 div 0; ())")

    def test_closures_currying_recursion(self):
        self.assertEqual(self.run_ml("val x = 1; fun f y z = x + y + z; val x = 100; val add2 = f 2; val main = add2 3"),6)
        self.assertEqual(self.run_ml("fun even 0 = true | even n = odd (n-1) and odd 0 = false | odd n = even(n-1); val main = odd 9"),True)
        self.assertEqual(self.run_ml("fun fact 0 = 1 | fact n = n * fact (n-1); val main = fact 10"),3628800)

    def test_values_patterns_and_type(self):
        self.assertEqual(self.run_ml("val id = fn x => x; val (a,b) = (id 1,id true); val main = case [a,2] of x::xs => x | [] => 0"),1)
        self.assertEqual(self.run_ml("val main : int = 3"),3)
        self.assertEqual(self.run_ml("val main = (fn x => x)(\"abc\\n\")"),"abc\n")
        self.assertTrue(self.run_ml("val same = fn x => x=x; val main = same [1,2] andalso same (true,\"x\")"))

    def test_datatypes_and_higher_order_basis(self):
        tree = """datatype 'a tree = Leaf of 'a | Node of 'a tree * 'a tree
        fun size (Leaf _) = 1 | size (Node (l,r)) = size l + size r
        val main = (size (Node (Leaf 2, Leaf 3)), size (Leaf true),
                    Node(Leaf 2,Leaf 3)=Node(Leaf 2,Leaf 3))"""
        self.assertEqual(self.run_ml(tree),(2,1,True))
        self.assertEqual(self.run_ml("datatype even = E0 | ES of odd and odd = OS of even; fun e E0=0 | e (ES o')=1+o o' and o (OS x)=1+e x; val main=e(ES(OS E0))"),2)
        self.assertEqual(self.run_ml("datatype ('a,'b) p = P of 'a * 'b; val main : (int,bool) p = P(1,true)").payload,(1,True))
        self.assertEqual(self.run_ml("val rec f = fn 0 => 1 | n => n*f(n-1); val main=f 5"),120)
        self.assertEqual(self.run_ml("val main=List.foldl (fn (x,a)=>x+a) 0 (List.filter (fn x=>x>2) (List.map (fn x=>x*2) [1,2,3]))"),10)
        self.assertEqual(self.run_ml("datatype t = C of int; val v=C 1; datatype t = C of bool; val main=C true").payload,True)
        for code in ("datatype t = C of int; val main=C true", "datatype t = C of int; val main=case C 1 of C=>0",
                     "datatype t = C of int->int; val main=C(fn x=>x)=C(fn x=>x)",
                     "datatype t = C; val old=C; datatype t = C; val main=old=C",
                     "val rec x = 1", "val main=let datatype t=C in C end"):
            with self.subTest(code=code), self.assertRaises(ml.Error): self.run_ml(code)

    def test_invalid_or_unsupported(self):
        invalid=["val main = if true then 1 else false", "val main = (fn x => x x)",
                 "val main = (fn x => x) = (fn y => y)", "val main = [1,true]", "val main = unbound",
                 "val main : bool = 1", "val main = (fn (x,x) => x) (1,1)", "val main = 1 div 0",
                 "val main = 9223372036854775807 + 1", "val main = case [] of x::xs => 1",
                 "val main = ref 1", "structure Main = struct val x = 1 end", "val main = 1.0",
                 "val main = let val x = 1 in", "val main = raise Fail \"bad\"", "infix 6 ++; val main = 1",
                 "fun true x = x; val main = true 1", "val main = (1 + false; ())"]
        for code in invalid:
            with self.subTest(code=code), self.assertRaises(ml.Error): self.run_ml(code)

    def test_resource_limits(self):
        with self.assertRaises(ml.Error): self.run_ml("fun loop x = loop x; val main = loop 0",fuel=100)
        with self.assertRaises(ml.Error): self.run_ml("val main = Henpeck.repeat(1000,Henpeck.auto)")
        with self.assertRaises(ml.Error): self.run_ml("val main = false",goal=ml.Goal("imp",0,""))
        with self.assertRaises(ml.Error): ml.decode_tree(b"SHIBA30-TREE/1\nAST\nN\tfoo\t0\t0\t-\t0\nR\t0\n",b"")

    def test_string_basis(self):
        source = r"""val join = String.concatWith "|"
        fun main text =
          if String.isPrefix "\u00e9" text andalso String.isSuffix "\u2605" text
             andalso String.isSubstring "\u22a2" text
          then join [String.substring (text, 1, 2), "", String.concat ["\u03b1", "\u03b2"]]
          else join []"""
        self.assertEqual(self.run_ml(source,filter_text="é⊢🙂★"),"⊢🙂||αβ")
        self.assertEqual(self.run_ml(source,filter_text="éa★"),"")
        self.assertEqual(self.run_ml(r'val main = String.substring ("\u00e9", 1, 0)'),"")
        self.assertEqual(self.run_ml('val main = String.isSubstring "" ""'),True)
        self.assertEqual(self.run_ml('val main = String.concatWith "," ["x"]'),"x")
        for start,size in ((-1,1),(0,-1),(2,0),(1,1),(0,ml.MAX_INT)):
            with self.subTest(start=start,size=size), self.assertRaisesRegex(ml.Error,"out of range"):
                self.run_ml(rf'val main = String.substring ("\u00e9", {start}, {size})'.replace("-","~"))
        with self.assertRaisesRegex(ml.Error,"surrogate"):
            self.run_ml(r'val main = "\ud800"')
        with self.assertRaisesRegex(ml.Error,"ML type mismatch"):
            self.run_ml("val main = String.concat [1]")

    def test_filter_protocol_and_limits(self):
        identity = "val main = fn text => text"
        exact = "é" * (ml.MAX_SOURCE // 2)
        self.assertEqual(self.run_ml(identity,filter_text=exact),exact)
        with self.assertRaisesRegex(ml.Error,"filter text byte limit"):
            self.run_ml(identity,filter_text=exact+"é")
        with self.assertRaisesRegex(ml.Error,"invalid UTF-8 filter text"):
            self.run_ml(identity,filter_text="\ud800")
        with self.assertRaisesRegex(ml.Error,"string resource limit"):
            self.run_ml("fun main text = String.concat [text,text,text,text]",filter_text="x"*ml.MAX_SOURCE)
        for code in ('fun main text = String.substring (text, 0, String.size text)',
                     'fun main text = if String.isSubstring "z" text then "" else text',
                     'fun main text = String.concatWith "" [text,text]',
                     'fun main text = case text of "' + "x"*512 + '" => "" | _ => text'):
            with self.subTest(code=code[:100]), self.assertRaisesRegex(ml.Error,"resource limit"):
                self.run_ml(code,filter_text="x"*512,fuel=100)
        with self.assertRaisesRegex(ml.Error,"ML type mismatch"):
            self.run_ml("fun main text = true",filter_text="proof")

        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"filter.sml"
            path.write_text(identity, encoding="utf-8")
            command = [sys.executable,ml.__file__,str(path),"--parser",str(args.parser.resolve()),"--filter-stdin"]
            original = "⊢ café\n\0".encode()
            result = subprocess.run(command,input=original,capture_output=True,check=True)
            self.assertEqual(result.stdout,original)
            for invalid in (b"\xff", b"x"*(ml.MAX_SOURCE+1)):
                with self.subTest(length=len(invalid)):
                    result = subprocess.run(command,input=invalid,capture_output=True)
                    self.assertNotEqual(result.returncode,0)
                    self.assertEqual(result.stdout,b"")
                    self.assertTrue(result.stderr.startswith(b"ChickenML: "))

    def test_goal_snapshot_protocol(self):
        prefix = b"CHICKENML-GOAL/1\n"
        self.assertEqual(ml.decode_goal_snapshot(prefix+b"imp\n1\np \xe2\x8a\xa2\np"),ml.Goal("imp",1,"p ⊢\np"))
        for payload in (b"imp\n0", b"\n0\n", b"\xff\n0\n", b"imp\n-1\n", b"imp\n+1\n",
                        b"imp\n01\n", b"imp\n1 \n", b"imp\n1_0\n", b"imp\n9223372036854775808\n",
                        b"imp\n0\n\xff", b"imp\n0\n"+b"x"*ml.MAX_SOURCE):
            with self.subTest(prefix=payload[:64]), self.assertRaises(ml.Error):
                ml.decode_goal_snapshot(prefix+payload)
        with self.assertRaisesRegex(ml.Error,"invalid goal snapshot"):
            self.run_ml("val main = Henpeck.noop",goal=ml.Goal("imp",-1,""))
        with self.assertRaisesRegex(ml.Error,"exclusive"):
            self.run_ml("val main = Henpeck.noop",goal=ml.Goal("imp",0,""),filter_text="")
        path = Path(ml.__file__).parent/"examples/tactics.sml"
        command = [sys.executable,ml.__file__,str(path),"--parser",str(args.parser.resolve()),"--snapshot-stdin"]
        result = subprocess.run(command,input=prefix+b"imp\n0\n",capture_output=True,check=True)
        self.assertTrue(result.stdout.startswith(b"CHICKENML-PLAN/1\nthenAll\nintro\n"))
        result = subprocess.run(command,input=prefix+b"imp\n0_\n",capture_output=True)
        self.assertNotEqual(result.returncode,0)
        self.assertEqual(result.stdout,b"")
        self.assertIn(b"invalid assumption count",result.stderr)

    def test_plan_wire_matches_native_shape_and_limits(self):
        leaf = ml.Plan("noop")
        self.assertEqual(ml.plan_wire(ml.Plan("repeat",(leaf,),256)),"CHICKENML-PLAN/1\nrepeat 256\nnoop\n")
        case_plan = self.run_ml("val main = Henpeck.cases (Henpeck.assumption, Henpeck.noop)")
        self.assertEqual(ml.plan_wire(case_plan),"CHICKENML-PLAN/1\ncases\nassumption\nnoop\n")
        with self.assertRaisesRegex(ml.Error,"ML type mismatch"):
            self.run_ml("val main = Henpeck.cases (true, Henpeck.noop)")
        for plan in (ml.Plan("intro\nnoop"), ml.Plan("thenAll",(leaf,)), ml.Plan("cases",(leaf,)), ml.Plan("intro",(leaf,)),
                     ml.Plan("complete"), ml.Plan("thenPair",(leaf,leaf)),
                     ml.Plan("repeat",(leaf,),True), ml.Plan("first",(leaf,leaf),1),
                     ml.Plan("repeat",(leaf,),257)):
            with self.subTest(plan=plan), self.assertRaises(ml.Error):
                ml.plan_wire(plan)
        for _ in range(ml.MAX_DEPTH-1):
            leaf = ml.Plan("repeat",(leaf,),0)
        self.assertEqual(len(ml.plan_wire(leaf).splitlines()),ml.MAX_DEPTH+1)
        with self.assertRaisesRegex(ml.Error,"resource limit"):
            ml.plan_wire(ml.Plan("repeat",(leaf,),0))
        shared = ml.Plan("noop")
        for _ in range(12):
            shared = ml.Plan("first",(shared,shared))
        with self.assertRaisesRegex(ml.Error,"resource limit"):
            ml.plan_wire(shared)

    def test_malformed_frontend_nodes(self):
        # A structurally valid projection can still have an invalid grammar shape.
        clause = ml.Node("fmrule",0,0,"",())
        binding = ml.Node("fvalbind",0,0,"",(clause,))
        bad_decl = ml.Node("fun_dec",0,0,"",(binding,))
        root = ml.Node("source_file",0,0,"",(bad_decl,))
        with self.assertRaisesRegex(ml.Error,"malformed Shiba30 syntax node"):
            ml.lower(b"",root)
        split_utf8 = b"SHIBA30-TREE/1\nAST\nN\tvid\t1\t2\t-\t-\n"
        with self.assertRaisesRegex(ml.Error,"invalid frontend span"):
            ml.decode_tree(split_utf8,"é".encode())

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
