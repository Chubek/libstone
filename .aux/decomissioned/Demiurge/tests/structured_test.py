"""Cross-backend structured programs, synthesis, and legacy regressions."""
from pathlib import Path
import json
import os
import subprocess
import sys
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
COMP=ROOT/"bin/demiurge"
sys.path.insert(0,str(ROOT/"SDK"))
import demiurge

def command(args,source=None,ok=True,env=None):
    r=subprocess.run(args,input=source,text=True,capture_output=True,timeout=40,env=env)
    if ok and r.returncode: raise AssertionError((args,r.stdout,r.stderr))
    if not ok and not r.returncode: raise AssertionError(("unexpected success",args,r.stdout))
    return r

class Structured(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.dir=Path(self.temp.name)

    def run_program(self,source,target,expected=None,error=None):
        p=self.dir/("out.c" if target=="c11" else "out")
        args=[COMP,"--structured","--emit",target,"-o",p,"-"]
        command(args,source)
        if target=="c11":
            exe=self.dir/"native"
            command([os.environ.get("CC","cc"),"-std=c11","-pedantic-errors","-DDEMIURGE_MAIN",p,"-o",exe])
        else: exe=p
        r=command([exe],ok=error is None)
        if expected is not None: self.assertEqual(r.stdout,expected)
        if error is not None: self.assertIn(error,r.stderr)

    def test_examples_all_backends(self):
        for file,expected in [("structured.dms","15\n30\n36\n"),("synthesized.dms","15\n36\n74\n")]:
            src=(ROOT/"examples"/file).read_text()
            for target in ("python","c11","mlvm","native"):
                with self.subTest(file=file,target=target): self.run_program(src,target,expected)
        ir=json.loads(demiurge.compile_file(ROOT/"examples/synthesized.dms",target="mir"))
        self.assertEqual(len(ir["witnesses"]),3)
        self.assertTrue(any("SequenceSynth" in x["solver"] for x in ir["witnesses"]))
        self.assertTrue(any("SyGuS" in x["solver"] for x in ir["witnesses"]))
        self.assertIn("mutation",ir["classes"][0]["methods"][0]["effects"])

    def test_functional_collections_recursion_and_loop_control(self):
        source="""
def inc(x: Int) -> Int:
    return x + 1
def even(x: Int) -> Bool:
    return x % 2 == 0
def plus(a: Int,b: Int) -> Int:
    return a + b
def fib(n: Int) -> Int:
    if n <= 1:
        return n
    else:
        return fib(n-1) + fib(n-2)
def main() -> Int:
    xs: List[Int] = map(inc, [0,1,2,3])
    ys: List[Int] = filter(even,xs)
    p: Pair[Int,Bool] = (fold(plus,ys,0), True)
    print(p[0])
    print(p[1])
    print(xs[-1])
    print(fib(7))
    n: Int = 0
    for i in range(10):
        if i == 2:
            continue
        if i == 4:
            break
        n += i
    print(n)
    while n < 8:
        n += 1
        if n == 7:
            continue
        print(n)
    return 0
"""
        for target in ("python","c11","mlvm"):
            with self.subTest(target=target): self.run_program(source,target,"6\ntrue\n4\n13\n4\n5\n6\n8\n")

    def test_inheritance(self):
        source="""
class Base:
    value: Int
    def read(self) -> Int:
        return self.value
    def report(self) -> Int:
        return self.read()
class Derived(Base):
    scale: Int
    def read(self) -> Int:
        return self.value * self.scale
def main() -> Int:
    d: Derived = Derived(3,4)
    b: Base = d
    print(b.read())
    print(b.report())
    return 0
"""
        for target in ("python","c11","mlvm"): self.run_program(source,target,"12\n12\n")

    def test_integer_and_short_circuit(self):
        source="""
def main() -> Int:
    print(-7 // 3)
    print(-7 % 3)
    print(7 // -3)
    print(7 % -3)
    print(False and (1 // 0 == 0))
    print(7 if True else 1 // 0)
    return 0
"""
        for target in ("python","c11","mlvm"): self.run_program(source,target,"-3\n2\n-3\n-2\nfalse\n7\n")
        bad="def main() -> Int:\n    print(9223372036854775807 + 1)\n    return 0\n"
        for target in ("python","c11","mlvm"): self.run_program(bad,target,error="overflow" if target!="python" else "signed 64-bit")

    def test_verified_contracts(self):
        src=(ROOT/"examples/verified.dms").read_text()
        for target in ("python","c11","mlvm","native"):
            self.run_program(src,target,"8\n")
            self.run_program(src.replace("increment(7)","increment(11)"),target,error="precondition failed")
        ir=json.loads(demiurge.compile_source(src,target="mir"))
        self.assertEqual(ir["witnesses"][0]["evidence"],"solver-checked-linear-contract")
        self.assertIn("check-sat",demiurge.compile_source(src,target="smtlib2"))
        bad=src.replace("result == v0 + 1","result == v0 + 2")
        r=command([COMP,"--structured","--emit","check","-"],bad,ok=False)
        self.assertIn("SMT contract not verified",r.stderr)

    def test_typed_rejections(self):
        cases=[
            ("def f(x: Int) -> Bool:\n    return x\n","expected Bool"),
            ("def f(x: Int) -> Int:\n    if x > 0:\n        return x\n","not all paths"),
            ("import os\n","module permits"),
            ("def f(x: Int) -> Int:\n    return hole(Int,[x],[([1],2),([1],3)])\n","SyGuS"),
            ("def f(xs: List[Int]) -> Int:\n    return reduce_hole(xs,[([1],True)])\n","invalid LibSynth"),
            ("def f(x: Int) -> Int:\n    return f(True)\n","expected Int"),
        ]
        for source,error in cases:
            with self.subTest(error=error):
                r=command([COMP,"--structured","--emit","check","-"],source,ok=False)
                self.assertIn(error,r.stderr)
        source=(ROOT/"examples/structured.dms").read_text()
        r=command([COMP,"--structured","--budget","1","-"],source,ok=False)
        self.assertIn("SyGuS",r.stderr)
        self.assertIn("synth-fun target",demiurge.compile_source(source,target="sygus",structured=True))

    def test_sdk_and_profiles(self):
        example=ROOT/"examples/synthesized.dms"
        result=demiurge.compile_file(example,target="inventory",plugins=[ROOT/"examples/structured-backend.lua"])
        self.assertIn("Counter.advance:Int",result)
        code=demiurge.compile_file(example,profile="C11")
        self.assertTrue(code.startswith("#define DEMIURGE_MAIN"))
        obj=json.loads(demiurge.compile_file(example,target="semantic"))
        self.assertEqual(bytes.fromhex(obj["bytes"])[:4],b"CCIR")
        self.assertEqual(obj["dialect"],"demiurge.structured.v1")
        # Custom NeoTMG location, rather than a hard-coded adjacent checkout.
        env=dict(os.environ,DEMIURGE_NEOTMG_PATH=str(ROOT.parent/"NeoTMG"))
        command([COMP,"--emit","check",ROOT/"examples/discover.dem"],env=env)

    def test_legacy_predicate_and_effects(self):
        bad='program P\nuse CLI\narg xs Ints "Input"\noperator bogus Int -> Bool "1"\nfilter ys bogus xs\nemit ys\n'
        target=self.dir/"legacy"
        for backend in ("python","mlvm"):
            command([COMP,"--emit",backend,"-o",target,"-"],bad)
            self.assertIn("expected Bool",command([target,"1","2"],ok=False).stderr)
            effect=self.dir/"effect"
            source='program P\noperator write Text -> Int '+json.dumps("Path(a0).write_text('done')")+'\nlet ignored write '+json.dumps(str(effect))+'\nconst x 1\nemit x\n' 
            command([COMP,"--emit",backend,"-o",target,"-"],source)
            command([target])
            self.assertEqual(effect.read_text(),"done")
            effect.unlink()
        pure='program P\npure operator unused Int -> Int "a0+1"\nlet y unused 2\nconst x 1\nemit x\n'
        self.assertNotIn('"name" : "y"',command([COMP,"--emit","lir","-"],pure).stdout)

if __name__=="__main__": unittest.main(verbosity=2)
