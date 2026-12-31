import ctypes
import json
import os
from pathlib import Path
import random
import subprocess
import tempfile
import unittest

from archbe import IRSynth, ProfileCollector, ExtensionPolicy, BackendBundle, SelectorBank, synthesize_bank, verify_bank
from archbe.backend import target_model, validate_expr
from archbe.irgen import compile_standard_architectures, generate_ir
from archml.diagnostics import ArchMLError
from archml.runtime import Target

ROOT=Path(__file__).resolve().parents[1]
ENGINE=Path(os.environ.get("ARCHBE_ENGINE",ROOT/"build/besynth"))
RULE=["proof",["mul","?x",2],["add","?x","?x"]]


class ArchBETest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dbs={d["architecture"]:d for d in compile_standard_architectures()}
        cls.sdk=IRSynth(ENGINE)
        cls.db=cls.dbs["RISCV64IM"]

    def synth(self,**kwargs):
        return self.sdk.synthesize(self.db,["x"],["mul","x",2],constants=[2],**kwargs)

    def test_move_and_catalogue(self):
        import archml.irgen as legacy
        import archbe.irgen as canonical
        from archml.irgen import isel
        from archbe.irgen import isel as current
        self.assertIs(isel,current)
        self.assertIs(legacy.generate_ir,canonical.generate_ir)
        self.assertEqual(len(self.dbs),18)
        for db in self.dbs.values():
            outputs=generate_ir("target-ir",[db])
            self.assertIn("TargetIR.json",outputs)

    def differential(self,db,bundle,model,nparams,rounds=256):
        self.assertTrue(self.sdk.verify(db,bundle))
        data=json.loads(bundle.files["Selection.json"])
        width=data["request"]["width"]
        mask=(1<<width)-1
        self.assertEqual(data["candidate"],json.loads(bundle.files["Selection.json"])["candidate"])
        target=Target(db)
        with tempfile.TemporaryDirectory() as raw:
            root=Path(raw)
            for name in ("Selector.c","Selector.h"):
                (root/name).write_bytes(bundle.files[name])
            subprocess.run(["cc","-std=c99","-Wall","-Wextra","-Werror","-pedantic",
                            "-shared","-fPIC",str(root/"Selector.c"),"-o",str(root/"libsel.so")],check=True)
            lib=ctypes.CDLL(str(root/"libsel.so"))
            lib.archbe_eval.argtypes=[ctypes.POINTER(ctypes.c_uint64),ctypes.c_size_t,ctypes.POINTER(ctypes.c_uint64)]
            lib.archbe_eval.restype=ctypes.c_int
            rng=random.Random(0xBEE5)
            for k in range(rounds):
                inputs=[rng.getrandbits(width) for _ in range(nparams)]
                if k==0:inputs=[mask]*nparams
                if k==1:inputs=[0]*nparams
                regs=[0]*db["registers"]["count"]
                values=dict(zip(data["request"]["inputs"],inputs))
                for leaf in data["live_ins"]:
                    v=leaf["value"]
                    regs[leaf["register"]]=values[v] if isinstance(v,str) else v
                regs=target.execute_program(bundle.files["Fragment.bin"],regs)
                expected=model(*inputs)&mask
                self.assertEqual(regs[data["result_register"]],expected)
                out=ctypes.c_uint64()
                self.assertEqual(lib.archbe_eval((ctypes.c_uint64*nparams)(*inputs),nparams,ctypes.byref(out)),1)
                self.assertEqual(out.value,expected)

    def test_proof_selected_real_isa(self):
        b=self.synth(rules=[RULE])
        self.assertEqual(b.files["candidate.sexp"],b"(add x x)\n")
        self.assertEqual(b.files["rewritten.sexp"],b"(add x x)\n")
        self.assertTrue(b.files["proof.fsp"].startswith(b"FSP1;"))
        self.assertTrue(b.files["rules.proofs"].startswith(b"ABR1;"))
        self.differential(self.db,b,lambda x:2*x,1,512)
        for name in ("RISCV32","AArch64"):
            db=self.dbs[name]
            b=self.sdk.synthesize(db,["x"],["mul","x",2],constants=[2],operations=["add"],rules=[RULE])
            self.differential(db,b,lambda x:2*x,1,128)

    def test_pgo_changes_real_instruction(self):
        p=ProfileCollector(self.db,100).observe("RISCV64IM.ADD",100,5000).observe("RISCV64IM.MUL",100,100).snapshot()
        b=self.synth(profile=p,rules=[RULE])
        self.assertEqual(b.files["candidate.sexp"],b"(mul x 2)\n")
        self.differential(self.db,b,lambda x:2*x,1)
        p["target_sha256"]="0"*64
        with self.assertRaises(ArchMLError): self.synth(profile=p)

    def test_scheduling_and_allocation(self):
        goal=["add",["xor","x","y"],["sub","x","y"]]
        b=self.sdk.synthesize(self.db,["x","y"],goal,height=3,operations=["add","sub","xor"])
        info=json.loads(b.files["Selection.json"])
        self.assertGreaterEqual(len(info["instructions"]),2)
        ready={v["id"]:0 for v in info["live_ins"]}
        for row in info["instructions"]:
            self.assertTrue(all(ready[v]<=row["cycle"] for v in row["args"]))
            ready[row["id"]]=row["cycle"]+row["latency"]
        self.differential(self.db,b,lambda x,y:(x^y)+(x-y),2)
        with self.assertRaises(ArchMLError):
            self.sdk.synthesize(self.db,["x","y"],["add","x","y"],registers=[5],operations=["add"])

    def test_pattern_heuristic_cannot_authorize_false_code(self):
        false=["pattern",["mul","?x",2],0]
        b=self.synth(rules=[false])
        self.assertEqual(b.files["rewritten.sexp"],b"(mul x 2)\n")
        self.assertEqual(b.files["candidate.sexp"],b"(add x x)\n")
        self.assertTrue(self.sdk.verify(self.db,b))
        with self.assertRaises(ArchMLError):
            self.synth(rules=[["proof",false[1],false[2]]])
        with self.assertRaises(ArchMLError):
            self.synth(rules=[["pattern",["mul","?x",2],"?unknown"]])

    def test_tampering(self):
        b=self.synth(rules=[RULE])
        for name in b.files:
            tampered=dict(b.files);tampered[name]+=b"x"
            with self.subTest(name=name),self.assertRaises(ArchMLError):
                self.sdk.verify(self.db,BackendBundle(tampered))
        with self.assertRaises(ArchMLError):
            self.sdk.verify(self.dbs["RISCV64"],b)
        with self.assertRaises(ArchMLError):
            self.sdk.verify(self.db,b,expected_request={"goal":"wrong"})

    def test_generated_selector_match(self):
        b=self.synth()
        with tempfile.TemporaryDirectory() as raw:
            root=Path(raw)
            for n in ("Selector.c","Selector.h"):
                (root/n).write_bytes(b.files[n])
            (root/"test.c").write_text("""
#include "Selector.h"
#include <assert.h>
int main(void){
 struct archbe_node a[]={{ARCHBE_PARAM,99,{0,0}},{ARCHBE_LITERAL,2,{0,0}},{ARCHBE_MUL,0,{0,1}}};
 uint32_t binding=999;assert(archbe_match(a,3,2,&binding,1)&&binding==0);
 a[1].value=3;assert(!archbe_match(a,3,2,&binding,1)&&binding==0);
 a[1].value=2;a[2].child[0]=2;assert(!archbe_match(a,3,2,&binding,1));
 uint64_t in=21,out=0;assert(archbe_eval(&in,1,&out)&&out==42);return 0;
}
""")
            subprocess.run(["cc","-std=c99","-Wall","-Wextra","-Werror","-pedantic",
                            "Selector.c","test.c","-o","sel"],cwd=root,check=True)
            subprocess.run([str(root/"sel")],check=True)

    def test_selector_bank(self):
        queries=[{"name":"double","inputs":["x"],"goal":["mul","x",2],"constants":[2]},
                 {"name":"xor","inputs":["x","y"],"goal":["xor","x","y"],"operations":["xor"]}]
        bank=synthesize_bank(self.sdk,self.db,queries)
        self.assertTrue(verify_bank(self.sdk,self.db,bank,expected_priority=["double","xor"]))
        with tempfile.TemporaryDirectory() as raw:
            root=Path(raw)/"bank";bank.write(root)
            self.assertTrue(verify_bank(self.sdk,self.db,SelectorBank.load(root)))
            (root/"test.c").write_text("""
#include "Bank.h"
#include <assert.h>
int main(void){
 struct archbe_node a[]={{ARCHBE_PARAM,99,{0,0}},{ARCHBE_LITERAL,2,{0,0}},{ARCHBE_MUL,0,{0,1}}};
 uint32_t binding[2];struct archbe_match_result r;
 assert(archbe_bank_match(a,3,2,binding,2,&r)&&r.rule==0&&r.size>0);
 uint64_t x=21,out=0;assert(archbe_bank_eval(r.rule,&x,1,&out)&&out==42);
 a[1].op=ARCHBE_PARAM;a[2].op=ARCHBE_XOR;
 assert(archbe_bank_match(a,3,2,binding,2,&r)&&r.rule==1);
 uint64_t pair[]={40,2};assert(archbe_bank_eval(r.rule,pair,2,&out)&&out==42);
 return 0;
}
""")
            subprocess.run(["cc","-std=c99","-Wall","-Wextra","-Werror","-pedantic","Bank.c","test.c","-o","run"],cwd=root,check=True)
            subprocess.run([str(root/"run")],check=True)
        bad=dict(bank.files);bad["Bank.c"]+=b"x"
        with self.assertRaises(ArchMLError):verify_bank(self.sdk,self.db,SelectorBank(bad))

    def test_public_irsynth_module(self):
        import archbe.backend as old_backend
        import archbe.irsynth.backend as new_backend
        import archbe.bank as old_bank
        import archbe.irsynth.bank as new_bank
        import archbe.extensions as old_ext
        import archbe.irsynth.extensions as new_ext
        from archbe.irsynth import IRSynth as public
        self.assertIs(old_backend,new_backend)
        self.assertIs(old_bank,new_bank)
        self.assertIs(old_ext,new_ext)
        self.assertIs(public, IRSynth)
        # Both module and dedicated command work on the complete native engine.
        for command in ([str(ROOT/"tools/irsynth")], ["python3","-m","archbe.irsynth"]):
            with tempfile.TemporaryDirectory() as raw:
                root=Path(raw)
                db=root/"target.archdb"
                db.write_text(json.dumps(self.db))
                result=root/"bundle"
                env={**os.environ,"PYTHONPATH":str(ROOT)}
                subprocess.run([*command,"synthesize",str(db),str(ROOT/"examples/double.json"),
                                "--engine",str(ENGINE),"-o",str(result)],env=env,check=True)
                subprocess.run([*command,"verify",str(db),str(result),"--engine",str(ENGINE)],env=env,check=True)
                self.assertTrue(self.sdk.verify(self.db,self.sdk.load(result)))

    def test_text_pipeline(self):
        spec={"engine":str(ENGINE),"inputs":["x"],"goal":["mul","x",2],
              "constants":[2],"rules":[RULE]}
        result=generate_ir("target-ir",[self.db],options={"besynth":spec})
        explicit=generate_ir("target-ir",[self.db],options={"irsynth":spec})
        self.assertIn("BESynth/Fragment.bin.hex",result)
        self.assertIn("IRSynth/Fragment.bin.hex",explicit)
        legacy=self.sdk.from_generated(result)
        canonical=self.sdk.from_generated(explicit)
        self.assertEqual(legacy.files,canonical.files)
        self.assertTrue(self.sdk.verify(self.db,canonical))
        with self.assertRaises(ArchMLError):
            self.sdk.from_generated({**result,**explicit})
        with self.assertRaises(ArchMLError):
            generate_ir("target-ir",[self.db],options={"irsynth":spec,"besynth":spec})

    def test_invalid_queries(self):
        for goal in (["add","x","z"],["bad","x"],["mul","x"],1<<64):
            with self.subTest(goal=goal),self.assertRaises(ArchMLError):
                self.sdk.synthesize(self.db,["x"],goal)
        with self.assertRaises(ArchMLError):
            self.sdk.synthesize(self.db,["x"],["mul","x",2],constants=[2],height=1)

    @unittest.skipUnless(os.environ.get("ARCHBE_EXTENS1BL_LIBRARY"),"optional Extens1bl runtime not configured")
    def test_real_extension_languages(self):
        lib=os.environ["ARCHBE_EXTENS1BL_LIBRARY"]
        cases={"ccamr":'return extens1bl("archbe.weight") + 2',
               "lazuli":'extens1bl("archbe.weight") + 2',
               "xtl":'expr {[extens1bl archbe.weight] + 2}'}
        for lang,text in cases.items():
            policy=ExtensionPolicy(lib,lang,text)
            b=self.synth(extension=policy)
            req=json.loads(b.files["Selection.json"])["request"]
            self.assertEqual(set(req["weights"].values()),{3})
            self.assertEqual(req["extension"]["language"],lang)
            self.assertTrue(self.sdk.verify(self.db,b,expected_request=req))
        proposal='[["proof",["mul","?x",2],["add","?x","?x"]]]'
        scripts={"ccamr":"return '"+proposal+"'","lazuli":"'"+proposal+"'","xtl":"set rules {"+proposal+"}"}
        for lang,text in scripts.items():
            rules=ExtensionPolicy(lib,lang,text).propose_rules("RISCV64IM",64,["mul","x",2])
            self.assertEqual(rules,[RULE])
            self.assertTrue(self.sdk.verify(self.db,self.synth(rules=rules)))
        bad=ExtensionPolicy(lib,"ccamr","return -1")
        with self.assertRaises(ArchMLError): self.synth(extension=bad)


if __name__=="__main__":
    unittest.main()
