import ctypes
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from archml import api as am
from archbe.irgen.target_ir import TargetIR
from archasm.api import assembler,specs,assemble_highlevel,disassemble
from archasm.native import Native,Error
from archasm.profiles import DirectiveRegistry,SyntaxProfile
from archasm.assembler import Assembler
from archasm.scripts import Scripts

ROOT=Path(__file__).resolve().parents[1]
REPO=ROOT.parents[1]
NATIVE=Native()
def engine(name,**kw):return assembler(name,native=NATIVE,**kw)
def tool(*args):
    p=subprocess.run([str(x) for x in args],capture_output=True,text=True)
    if p.returncode:raise AssertionError(f"{args}: {p.stderr}")
    return p.stdout

class Tests(unittest.TestCase):
    def test_every_profile(self):
        count=0;native=0;profiles=0
        for path in specs():
            db=am.compile_file(path);t=TargetIR(db);a=Assembler(db,native=NATIVE)
            records=[]
            for op in t.operations.values():
                args={}
                for d in op["operands"]:
                    if d["kind"] in am.NUMERIC_OPERAND_KINDS:v=d["bounds"][0]
                    elif d["kind"]=="string":v="a Unicode name λ"
                    elif d["kind"]=="register_name":v="%test"
                    else:v="test"
                    if d["cardinality"] in ("some","many"):v=[v]
                    args[d["name"]]=v
                records.append(t.record(op["name"],args))
            source=lambda recs:"\n".join(".op "+r["op"]+" "+json.dumps(r["operands"]) for r in recs)
            result=a.assemble(source(records),format="tir")
            self.assertEqual(json.loads(result.artifact),t.program(records),db["architecture"])
            binary=[r for r in records if t.operations[r["op"]]["encoding"] or t.operations[r["op"]]["wire"]]
            if binary:
                result=a.assemble(source(binary))
                expected=t.encode(t.program(binary))
                self.assertEqual(result.artifact,expected,db["architecture"])
                self.assertEqual(a.assemble(disassemble(db,expected,structured=True)).artifact,expected)
            profiles+=1;count+=len(records);native+=len(binary)
        self.assertEqual((profiles,count,native),(18,886,871))
    def test_golden_vectors(self):
        count=0
        for path in specs():
            if path.name!="root.arch" and path.stem!="rv64im":continue
            table=path.parent/"encoding-golden.tsv"
            if not table.exists():continue
            a=assembler(str(path),native=NATIVE)
            for line in table.read_text().splitlines():
                if not line or line.startswith("#"):continue
                raw,source=line.split("\t",1)
                self.assertEqual(a.assemble(source).artifact,bytes.fromhex(raw),(path,source))
                count+=1
        self.assertGreater(count,400)
        print("golden vectors:",count)
    def test_directives_and_qmr(self):
        a=engine("RISCV64IM")
        source=r'''
{% for i=1,data.n do %}
addi x1, x1, {{ i }}
{% end %}
.macro pair d,s
%%loop:
add \d, \s, \s
add \d, \d, \s
.endmacro
!pair x3,x4
!pair x5,x6
.define N, 3
.struct Pair, a:u32,b:u8[4],c:u64
.data
.instance Pair, object
.long Pair.c
.long N*4
.assert Pair.size==16
'''
        r=a.assemble(source,defines={"n":3})
        self.assertEqual(r.structures["Pair"].size,16)
        self.assertEqual(r.structures["Pair"].fields["c"]["offset"],8)
        self.assertEqual(len([s for s in r.symbols if s.name.startswith("__aa_")]),2)
        self.assertEqual(next(s for s in r.sections if s.name==".data").data,bytes(16)+bytes.fromhex("080000000c000000"))
        self.assertEqual(len(r.records),7)
        with tempfile.TemporaryDirectory() as d:
            root=Path(d);(root/"inc.qmr").write_text("addi x1,x1,2")
            r=a.assemble("{% include 'inc.qmr' %}",name=str(root/"main.qmr"),include_root=root)
            self.assertEqual(r.artifact,a.assemble("addi x1,x1,2").artifact)
            with self.assertRaises(Error):a.assemble("{% include '../outside' %}",name=str(root/"main.qmr"),include_root=root)
    def test_sdk_directive(self):
        a=engine("AMD64")
        a.registry.register_action("emit_pair",lambda ctx,x,y:ctx.call("emit_data",2,x,y))
        a.registry.load('directive pair layout 2 2 emit_pair ["$args"];')
        a.registry.register("double",1,1,lambda ctx,x:ctx.call("emit_data",1,x,x))
        self.assertEqual(a.assemble(".pair 12,13\n.double 7").artifact,b"\x0c\x00\x0d\x00\x07\x07")
        with self.assertRaises(Error):a.registry.load('directive text layout 0 0 select_section [];')
        with self.assertRaises(Error):a.registry.load('directive broken layout 3 2 action [];')
        with self.assertRaises(Error):a.assemble(".pair 1")
    def test_syntax(self):
        gas=engine("AMD64",syntax="amd64-gas")
        intel=engine("AMD64",syntax="amd64-intel")
        self.assertEqual(gas.assemble("movq %rbx,%rax\nnotq %rdx").artifact,intel.assemble("mov rax,rbx\nnot rdx").artifact)
        a=engine("AArch64",syntax="aarch64")
        self.assertEqual(a.assemble("add x1,x2,x3").artifact.hex(),"4100038b")
        with self.assertRaises(Error):gas.assemble("movq %rbx, 17")
        with self.assertRaises(Error):engine("AArch64",syntax="amd64-gas")
        text='profile collision AMD64 {"register_prefix":"","immediate_prefix":"","fallback":false}; form mov {"tokens":["REG"],"render":"not $1"}; form mov {"tokens":["REG"],"render":"not $1"};'
        with self.assertRaises(Error):SyntaxProfile(text,intel.db,NATIVE)
    def test_text_word_records(self):
        self.assertEqual(engine("NVPTX").assemble("add.s32 %r1, %r2, %r3;\nret;",format="text").artifact,b"add.s32 %r1, %r2, %r3;\nret;\n")
        d=engine("DXIL").assemble("%c = call i32 @dx.op.threadId.i32(i32 93, i32 1)",format="tir")
        self.assertEqual(json.loads(d.artifact)["records"][0]["op"],"ThreadId")
        a=engine("SPIRV")
        r=a.assemble('OpEntryPoint 6, %1, "kernel", %2\nOpReturn',format="spirv",spirv_bound=3)
        self.assertEqual(r.artifact[:20],bytes.fromhex("0302230700000100000000000300000000000000"))
        with self.assertRaises(Error):a.assemble('OpEntryPoint 6, %1, "kernel", %2',format="spirv",spirv_bound=2)
    def test_objects_and_dwarf(self):
        a=engine("AMD64")
        source='.text\n.global start\n.type start,@function\nstart: mov rax,rbx\nnot rax\n.size start,.-start\n.data\n.global pointer\npointer: .quad start+3\n.bss\n.zero 16'
        with tempfile.TemporaryDirectory() as d:
            d=Path(d)
            for fmt,descriptor in (("elf","elf64le"),("coff","coff64"),("macho","macho64le")):
                r=a.assemble(source,format=fmt)
                NATIVE.verify(a.formats/(descriptor+".abfo"),r.artifact)
                self.assertEqual(len(r.relocations),1)
                self.assertEqual(r.relocations[0].addend,3)
                f=d/f"input.{fmt}";f.write_bytes(r.artifact)
                if fmt=="elf":
                    self.assertIn("R_X86_64_64",tool("readelf","-r",f))
                    self.assertIn("start + 3",tool("readelf","-r",f))
                elif fmt=="coff":
                    self.assertIn("IMAGE_REL_AMD64_ADDR64",tool("objdump","-r",f))
            r=a.assemble('.text\n.global start\n.file "example.asm"\n.loc 10,2\nstart: mov rax,rbx\n.loc 11,1\nnot rax',format="elf",debug=True)
            f=d/"debug.o";f.write_bytes(r.artifact)
            self.assertIn("example.asm",tool("readelf","--debug-dump=decodedline",f))
            self.assertIn(".rela.debug_line",tool("readelf","-r",f))
            exe=d/"linked"
            tool("ld","-e","start","-o",exe,f)
            lines=tool("readelf","--debug-dump=decodedline",exe)
            self.assertIn("0x401000",lines);self.assertIn("0x401003",lines)
        for t,fmt in [("RISCV32","elf32le"),("RISCV64IM","elf64le"),("AArch64","elf64le")]:
            a=engine(t);r=a.assemble(".data\n.global ref\nref: .long 8",format="elf")
            NATIVE.verify(a.formats/(fmt+".abfo"),r.artifact)
    def test_scripts(self):
        lib=os.environ.get("ARCHASM_EXTENS1BL_LIBRARY")
        if not lib or not Path(lib).is_file():self.skipTest("Extens1bl not built")
        available=Scripts(lib).available();print("Extens1bl providers:",", ".join(available))
        snippets={
          "ccamr":'local r=extens1bl("archasm.arg",1)\nreturn { {kind="instruction",text="not "..r} }',
          "lazuli":'r=extens1bl("archasm.arg",1)\n[{"kind"=>"instruction","text"=>"not "+r}]',
          "xtl":'list [dict create kind instruction text "not [extens1bl archasm.arg 1]"]',
        }
        for lang in set(available)&snippets.keys():
            a=engine("AMD64",scripts=lib)
            source=f".scriptmacro flip {lang} r\n{snippets[lang]}\n.endscript\n!flip rax"
            self.assertEqual(a.assemble(source).artifact.hex(),"48f7d0",lang)
        if "ccamr" in available:
            a=engine("RISCV64IM",scripts=lib)
            self.assertEqual(a.assemble('addi x1,x1,@{ccamr:i64|return 7}@').artifact,a.assemble("addi x1,x1,7").artifact)
            self.assertEqual(a.assemble('.template ccamr\nreturn { {kind="record",op="ADDI",operands=\'{"rd":1,"rs1":1,"imm":9}\'} }\n.endscript').records[0]["operands"]["imm"],9)
    def test_highlevel(self):
        if not os.environ.get("ARCHASM_HASM_PARSER"):self.skipTest("LLSynth parser not built")
        a=engine("AMD64")
        r=assemble_highlevel(a,'global x: u64 = 7; type Pair {a:u32;b:u8[4];} routine f { insn "mov rax, rbx"; repeat 2 { insn "not rax"; } } coroutine c { state start { insn "mov rax, rbx"; } state resume { insn "not rax"; } }',format="elf")
        self.assertEqual(r.structures["Pair"].size,8);self.assertEqual(len(r.records),5)
        self.assertEqual(len(r.relocations),2)
        with self.assertRaises(Error):assemble_highlevel(a,"global x: u8 = 256;",format="elf")
    def test_local_references_and_archbe(self):
        a=engine("RISCV64IM")
        result=a.assemble("addi x1,x0,@next\nnext: addi x2,x0,1",base=0x10000000)
        self.assertEqual(result.artifact,a.assemble("addi x1,x0,4\naddi x2,x0,1").artifact)
        self.assertEqual(a.assemble("addi x1,x0,@next\nnext: addi x2,x0,1",format="elf").records[0]["operands"]["imm"],4)
        from archbe.irgen.assembler_script import emit
        with tempfile.TemporaryDirectory() as name:
            d=Path(name);cmd=Path(os.environ["ARCHASM_TEST_CLI"])
            files=emit({"database":engine("AMD64").db,"options":{"assembler":"archasm","assembler_program":str(cmd),"assembler_format":"bin","archasm_syntax":"amd64-gas"}})
            for k,v in files.items():(d/k).write_text(v)
            (d/"input.s").write_text("movq %rbx,%rax\n")
            tool("sh",d/"Assembler.sh","-o",d/"out.bin",d/"input.s")
            self.assertEqual((d/"out.bin").read_bytes().hex(),"4889d8")
    def test_fail_closed(self):
        a=engine("AMD64")
        for src in ("mov r9,rax",".byte 999",".define x,x",".macro m\n!m\n.endmacro\n!m",".align 3",
                    ".quad missing",".extern e\n.quad e",".op MOV {\"dst\":99,\"src\":1}",".bss\n.byte 1",".assert 0",
                    ".define c, 5\n.define c, 6",".org 4\n.org 3"):
            with self.subTest(src=src),self.assertRaises((Error,am.ArchMLError)):a.assemble(src)
        with self.assertRaises(Error):a.assemble(".extern foo\n.long @foo",format="coff")
        with self.assertRaises(Error):a.assemble(".extern foo\n.quad foo\n.reloc 8,999,foo",format="elf")
        with self.assertRaises(Error):engine("DXIL").assemble("%x = call i32 @dx.op.threadId.i32(i32 93, i32 1)")
if __name__=="__main__":unittest.main()
