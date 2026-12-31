"""Cross-profile target IR: independent binary golden and descriptor tests."""
import copy
import json
from pathlib import Path
import random
import shutil
import subprocess
import sys
import tempfile
import unittest

from archml import database
from archml.compiler import compile_file
from archml.diagnostics import ArchMLError
from archml.irgen.core import compile_standard_architectures, generate_ir, standard_spec_entry_points
from archml.irgen.target_ir import TargetIR
from archml.runtime import Target

ROOT=Path(__file__).resolve().parents[1]


class ArchitectureIRTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dbs=compile_standard_architectures()
        cls.by_name={d["architecture"]:TargetIR(d) for d in cls.dbs}

    def test_all_standard_profiles_and_every_encoding(self):
        rng=random.Random(44)
        self.assertEqual(len(self.dbs),18)
        count=0
        for db in self.dbs:
            ir=self.by_name[db["architecture"]]; codec=Target(db)
            self.assertNotEqual(ir.model["execution"],"unknown")
            for inst in db["instructions"]:
                for mode in range(3):
                    operands={}
                    for o in inst["operands"]:
                        if o["kind"]=="reg":lo,hi=o.get("register_range",(0,db["registers"]["count"]-1))
                        elif o["signed"]:lo,hi=-(1<<(o["width"]-1)),(1<<(o["width"]-1))-1
                        else:lo,hi=0,(1<<o["width"])-1
                        operands[o["name"]]=(lo,hi,rng.randint(lo,hi))[mode]
                    blob=codec.encode(inst["name"],operands)
                    with self.subTest(arch=ir.architecture,op=inst["name"],mode=mode):
                        lifted=ir.lift(blob)
                        self.assertEqual(lifted["records"],[{"op":inst["name"],"operands":operands}])
                        self.assertEqual(ir.encode(lifted),blob)
                        self.assertEqual(ir.render(lifted),codec.disassemble(blob)+"\n")
                        count+=1
        self.assertGreater(count,2500)

    def test_goldens_mixed_streams(self):
        for path in standard_spec_entry_points():
            db=compile_file(path);ir=self.by_name[db["architecture"]]
            if not db["instructions"]:continue
            blobs=[]
            for line in path.with_name("encoding-golden.tsv").read_text().splitlines():
                if line and not line.startswith("#"):
                    b=bytes.fromhex(line.split("\t")[0]);blobs.append(b)
            blob=b"".join(blobs)
            self.assertEqual(ir.encode(ir.lift(blob)),blob,ir.architecture)

    def test_variable_word_records(self):
        for arch in ("SPIRV","SYCLSPIRV64OpenCL"):
            ir=self.by_name[arch]
            p=ir.program([ir.record("OpEntryPoint",{"model":0,"function":2,"name":"hello","interfaces":[3,4]}),
                          ir.record("OpTypeFunctionVariadic",{"result_id":11,"return_type":1,"parameter_types":[2,3]}),
                          ir.record("OpConstantWords",{"result_type":1,"result_id":12,"words":[0x11223344,0x55667788]})])
            b=ir.encode(p)
            # Independent SPIR-V word layout: opcode15,7 words; model, id, NUL-padded literal, two IDs.
            self.assertEqual(b[:28],bytes.fromhex("0f000700000000000200000068656c6c6f0000000300000004000000"))
            self.assertEqual(ir.lift(b),p)
            for raw in (b[:3],b[:-1],bytes.fromhex("0f000000"),bytes.fromhex("0f000400000000000200000061616161")):
                with self.assertRaises(ArchMLError):ir.lift(raw)
            with self.assertRaises(ArchMLError):ir.record("OpEntryPoint",{"model":0,"function":0,"name":"x"})
            # Fixed and variable descriptions may share encodings. Canonical
            # lifting prefers the fixed form for byte-exact compatibility.
            overlap=ir.program([ir.record("OpTypeFunctionVariadic",{"result_id":11,"return_type":1,"parameter_types":[]})])
            self.assertEqual(ir.encode(ir.lift(ir.encode(overlap))),ir.encode(overlap))

    def test_textual_profiles_and_invalid_records(self):
        d=self.by_name["DXIL"];p=d.program([d.record("ThreadId",{"result":"%id","component":1})])
        self.assertEqual(d.render(p),"%id = call i32 @dx.op.threadId.i32(i32 93, i32 1)\n")
        with self.assertRaises(ArchMLError):d.encode(p)
        with self.assertRaises(ArchMLError):d.record("ThreadId",{"result":"%id","component":3})
        with self.assertRaises(ArchMLError):d.record("ThreadId",{"result":"%x;evil","component":1})
        n=self.by_name["NVPTX"];q=n.program([n.record("Add32",{"dst":"%r3","lhs":"%r1","rhs":"%r2"}),n.record("Return",{})])
        self.assertEqual(n.render(q),"add.s32 %r3, %r1, %r2;\nret;\n")
        with self.assertRaises(ArchMLError):n.encode(q)
        with self.assertRaises(ArchMLError):n.validate(p)
        p["target_sha256"]="wrong"
        with self.assertRaises(ArchMLError):d.validate(p)

    def test_core_schema_validation(self):
        db=next(d for d in self.dbs if d["architecture"]=="SPIRV")
        for mutation in (lambda d:d["ir_model"].update(execution="magic"),
                         lambda d:d["ir_operations"][0]["operands"][0].update(width=0),
                         lambda d:d["ir_operations"][0].update(encoding="absent"),
                         lambda d:d["ir_operations"].append(copy.deepcopy(d["ir_operations"][0]))):
            invalid=copy.deepcopy(db);mutation(invalid)
            with self.assertRaises(ArchMLError):database.dumps(invalid)

    def test_generated_c99_all_descriptors(self):
        cc=shutil.which("cc")
        if not cc:self.skipTest("C99 compiler unavailable")
        files=generate_ir("target-ir",self.dbs)
        self.assertEqual(files,generate_ir("target-ir",list(reversed(self.dbs))))
        self.assertEqual(set(files),{"IR.c","IR.h","TargetIR.json"})
        catalogue=json.loads(files["TargetIR.json"])
        self.assertEqual(len(catalogue["architectures"]),18)
        runner=r'''
#include "IR.h"
#include <assert.h>
#include <string.h>
int main(void){
    size_t i,j;archml_tir_arg args[128];archml_tir_record recs[2];archml_tir_program p;
    assert(archml_tir_architecture_count==18);
    assert(archml_tir_operation_count>850);
    for(i=0;i<archml_tir_operation_count;i++){
        const archml_tir_operation *op=archml_tir_operations+i;
        size_t n=0;
        for(j=0;j<op->operand_count;j++){
            const archml_tir_operand *a=op->operands+j;
            if(strcmp(a->cardinality,"optional")==0||strcmp(a->cardinality,"many")==0)continue;
            args[n].name=a->name;args[n++].value=a->low?a->low:strcmp(a->kind,"register_name")==0?"%r1":"name";
        }
        assert(archml_tir_validate(op,args,n));
        assert(archml_tir_init(&p,op->architecture,recs,2));
        assert(archml_tir_append(&p,op->name,args,n));
        assert(archml_tir_verify(&p));
        if(n){args[0].name="__unknown__";assert(!archml_tir_verify(&p));}
    }
    assert(archml_tir_init(&p,"DXIL",recs,2));
    args[0].name="result";args[0].value="%x";args[1].name="component";args[1].value="3";
    assert(!archml_tir_append(&p,"ThreadId",args,2));assert(p.count==0);
    args[1].value="2";assert(archml_tir_append(&p,"ThreadId",args,2));
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as work:
            for n,s in files.items():(Path(work)/n).write_text(s)
            (Path(work)/"test.c").write_text(runner)
            subprocess.run([cc,"-std=c99","-Wall","-Wextra","-Werror","-pedantic","IR.c","test.c","-o","test"],cwd=work,check=True)
            subprocess.run(["./test"],cwd=work,check=True)

    def test_dispatch_json_api(self):
        from archml.irgen.api import dispatch
        db=next(d for d in self.dbs if d["architecture"]=="RISCV32")
        p=dispatch("target_ir_lift",db,"b3003100")
        self.assertEqual(dispatch("target_ir_encode",db,p),"b3003100")
        self.assertEqual(dispatch("target_ir_render",db,p),"add x1, x2, x3\n")
        self.assertEqual(dispatch("target_ir_program",db,p["records"]),p)

    def test_cli_end_to_end(self):
        with tempfile.TemporaryDirectory() as raw:
            p=Path(raw);db=p/"d.archdb";src=p/"a.s";result=p/"p.json";out=p/"p.bin"
            src.write_text("add x1, x2, x3\n")
            def cmd(*args):
                subprocess.run([sys.executable,"-m","archml",*map(str,args)],cwd=ROOT,check=True,capture_output=True)
            cmd("compile",ROOT/"stdspec/riscv/rv32i.arch","-o",db)
            cmd("ir-lift",db,src,"--format","assembly","-o",result)
            cmd("ir-emit",db,result,"-o",out)
            self.assertEqual(out.read_bytes(),bytes.fromhex("b3003100"))
            cmd("irgen","target-ir",db,"-o",p/"generated")
            self.assertTrue((p/"generated/TargetIR.json").exists())
