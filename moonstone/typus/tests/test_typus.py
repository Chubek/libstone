"""Integration suite. Each assertion runs the distributed CLI in a new process."""
import json
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
P, T, S, L, C, E = ['examples/' + n + '.typ' for n in
                   ('Peano', 'Types', 'STLC', 'Logic', 'Cube', 'Effects')]

class TestTypus(unittest.TestCase):
    def cli(self, *args, error=None):
        p = sp.run([sys.executable, 'typus', *args], cwd=ROOT, timeout=8,
                   capture_output=True, text=True)
        self.assertNotIn('Traceback', p.stderr)
        if error is not None:
            self.assertNotEqual(p.returncode, 0, args)
            self.assertIn(error, p.stderr)
        else:
            self.assertEqual(p.returncode, 0, p.stderr)
        return p.stdout.strip()

    def book(self, src, error=None):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'book.typ'
            path.write_text(src)
            self.cli('check', path, error=error)

    def test_examples(self):
        for f in (ROOT/'examples').glob('*.typ'):
            with self.subTest(f=f):
                self.assertIn('OK', self.cli('check', f))

    def test_nat(self):
        for expr, want in [('Add(2,3)','5'), ('Multiply(4,3)','12'),
                           ('Add(Zero,Succ(Zero))','1'),
                           ('Nat_rec(Int,0,lambda x : Nat => lambda r : Int => r+1,3)','3')]:
            self.assertEqual(self.cli('normalize', P, expr), want)

    def test_induction(self):
        self.book('import "'+str(ROOT/P)+'"\n' + """
        theorem byInduction : forall n : Nat. Equal(Nat,n,n) =
            Nat_ind(lambda n : Nat => Equal(Nat,n,n),
              Refl(Nat,Zero),
              lambda n : Nat => lambda ih : Equal(Nat,n,n) => Refl(Nat,Succ(n)))
        """)

    def test_vector(self):
        self.assertEqual(self.cli('normalize', P,
            'Vec_rec(Int,Int,0,lambda n : Nat => lambda x : Int => '
            'lambda xs : Vec(Int,n) => lambda r : Int => x + r,1,sample)'), '42')
        self.cli('verify', P, 'sample', 'Vec(Int,0)', error='expected')
        self.cli('verify', P, 'sample', 'Vec(Int,Add(1,0))')
        self.cli('verify', P, 'Sized_data(Int,packed)', 'Vec(Int,1)')
        self.assertEqual(self.cli('infer', P, 'snd(dynamic)'), 'Vec(Int, Succ(Zero))')

    def test_proof(self):
        self.cli('verify', P, 'Refl(Nat,0)', 'Equal(Nat,0,1)', error='expected')
        self.cli('verify', P, 'lambda y : Nat => y', 'forall x : Nat. Nat')
        self.cli('verify', P, 'Type', 'Type', error='expected')
        self.book('theorem lie(P : Prop) : P = Type', error='expected')
        self.book('theorem lie(P Q : Prop) : P -> Q = lambda x : P => x', error='expected')

    def test_shadow(self):
        self.cli('verify', L, 'lambda a : Int => lambda b : Int => a','Int -> Int -> Int')
        self.assertEqual(self.cli('normalize', L, '(lambda x : Int => lambda x : Int => x)(1,2)'), '2')

    def test_reject_declarations(self):
        for src, msg in [
            ('alias A = B', 'unknown name'),
            ('alias A = 5', 'alias must'),
            ('primitive X : Type primitive X : Type','duplicate'),
            ('def f : Int = True','expected'),
            ('alias A = @','unexpected'),
            ('inductive Bad : Type { Wrap : (Bad -> Int) -> Bad }','non-positive'),
            ('inductive Bad : Type { Wrap : Type -> Bad }','universe'),
            ('inductive Bad : Type { Wrap : Bool }','must construct'),
            ('compute F : Bool -> Bool { F(True) => True }','incomplete'),
            ('compute F : Bool -> Bool { F(b) => F(b) }','decrease'),
            ('compute F : Bool -> Bool { F(b) => 0 }','expected'),
            ('record Foo { a : Int a : Bool }','duplicate'),
            ('theory Bad { sort A axiom A : Missing }','unknown sort'),
            ('def f : Int -> Unit = lambda x : Int => x','expected')]:
            with self.subTest(src=src):
                self.book(src, error=msg)

    def test_records(self):
        self.assertEqual(self.cli('normalize', T, 'Pair_first(String,Int,person)'), '"Ada"')
        self.assertEqual(self.cli('normalize', T, 'unUserId(MkUserId(4))'),'4')
        self.cli('verify', T, '4', 'UserId', error='expected')
        self.cli('verify', T, 'pair(1.0,2.0)', 'Coordinate')
        self.cli('verify', T, 'pair(1.0,True)', 'Coordinate', error='expected')

    def test_subtypes(self):
        self.cli('subtype', T, 'Producer(UInt8)', 'Producer(UInt16)')
        self.cli('subtype', T, 'Consumer(UInt16)', 'Consumer(UInt8)')
        self.cli('subtype', T, 'Cell(UInt8)', 'Cell(UInt16)', error='no subtype')
        self.cli('subtype', T, 'Point3D', 'Point2D')
        self.book('subtype Int <: String subtype String <: Int', error='cycle')

    def test_refine(self):
        self.cli('verify', T, '6+6', 'Month')
        self.cli('verify', T, '13', 'Month', error='cannot establish')
        self.cli('verify', T, '0', 'Month', error='cannot establish')

    def test_class(self):
        self.assertEqual(self.cli('normalize', T, 'Eq_eq(Int,2,3)'), 'False')
        self.cli('infer', T, 'same(Bool,True,True)', error='missing instance')
        self.book('class C(A : Type) { m : A } instance C(Int) {}', error='missing methods')

    def test_effects(self):
        self.cli('infer', E, 'IO_Write("hello")', error='unhandled effect')
        self.book('effect IO { Read : Unit -> String } def f : Unit -> String = lambda x : Unit => IO_Read(x)', error='unhandled')
        self.book('resource F { ownership = linear } def f : F -> Unit = lambda x : F => unit', error='must occur once')
        self.book('resource F { ownership = linear } signature both : F -> F -> Unit def f : F -> Unit = lambda x : F => both(x,x)', error='must occur once')

    def test_pts(self):
        expr = 'forall A : Star. A -> A'
        self.assertEqual(self.cli('infer', C, expr, '--theory', 'SystemF'), 'Star')
        self.cli('infer', C, expr, '--theory', 'LambdaArrow', error='forbidden product')

    def test_stlc(self):
        expr = 'Apply(Lambda("x",TInt,Var("x")),Integer(2))'
        self.assertEqual(self.cli('infer', S, expr), 'TInt')
        self.assertEqual(self.cli('infer', S, 'Var("x")', '--context', 'extend(Empty,"x",TBool)'), 'TBool')
        self.cli('infer', S, 'Var("x")', error='no derivation')
        self.cli('infer', S, 'Plus(Integer(1),Boolean(True))', error='no derivation')
        self.cli('infer', S, 'Integer(True)', error='expected')
        self.cli('infer', S, expr, '--depth','1',error='no derivation')
        tree = json.loads(self.cli('derive', S, expr))
        self.assertEqual(tree['rule'], 'T_App')
        self.assertEqual(tree['premises'][0]['rule'], 'T_Abs')
        self.cli('derive', S, 'HasType(Empty,Integer(1),TBool)', error='no derivation')

    def test_patterns(self):
        self.assertEqual(self.cli('normalize', T, 'Sum(Cons(Int,3,Cons(Int,5,Nil(Int))))'),'8')
        self.assertEqual(self.cli('normalize', T, 'BothTrue(True,False)'), 'False')
        self.book('compute F : Bool -> Bool { F(True) => True F(x) => False }', error='overlapping')
        self.book('compute F : Bool -> Bool -> Bool { F(True,x) => True F(False,False) => False }', error='incomplete')

    def test_eval(self):
        path = 'examples/Eval.typ'
        self.cli('derive',path,'Eval(Sum(Lit(2),Lit(3)),5)')
        self.cli('derive',path,'Eval(Sum(Lit(2),Lit(3)),4)',error='no derivation')

    def test_exports(self):
        self.assertEqual(json.loads(self.cli('emit', S))['module'], 'STLC')
        self.assertIn('expr = Var', self.cli('emit', S, '--format', 'asdl'))
        self.assertIn('end{document}', self.cli('document', L, '--format', 'latex'))
        self.assertIn('theorem swap', self.cli('document', L))
        self.assertIn('signature close', self.cli('audit', E))
        self.assertIn('let rec infer_at', self.cli('generate', S, '--backend','ocaml'))

    @unittest.skipUnless(shutil.which('c++'), 'C++ compiler unavailable')
    def test_cpp(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d)
            (path/'stlc.hpp').write_text(self.cli('generate', S, '--backend', 'c++'))
            sp.run(['c++','-std=c++17','-I',d,ROOT/'tests/native.cpp','-o',path/'test'],check=True)
            sp.run([path/'test'],check=True)

    @unittest.skipUnless(shutil.which('ocamlc'), 'ocamlc unavailable')
    def test_ml(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d)
            (path/'stlc.ml').write_text(self.cli('generate', S, '--backend', 'ocaml'))
            shutil.copy(ROOT/'tests/native.ml', path)
            sp.run(['ocamlc','stlc.ml','native.ml','-o','test'],cwd=d,check=True)
            sp.run([path/'test'],check=True)

if __name__ == '__main__':
    unittest.main()
