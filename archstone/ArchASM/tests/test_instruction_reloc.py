"""Instruction relocation tests, with independent assembler/linker oracles."""
import os
import platform
import re
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path
from archasm.api import assembler
from archasm.native import Error,Native


def run(*args):
    p=subprocess.run([str(x) for x in args],capture_output=True,check=True)
    return p.stdout.decode("utf-8","replace")

def tool(name):
    return shutil.which(name) or shutil.which(name+"-19")

def section(result,name=".text"):
    return next(s for s in result.sections if s.name==name).data

def asm(target,source,format="bin",**kw):
    syntax=kw.pop("syntax",None)
    return assembler(target,syntax=syntax).assemble(source,format=format,preprocess=False,**kw)

def rows(result):return [(r.offset,r.type,r.width,r.addend,r.symbol) for r in result.relocations]


def decode_a64_branch(word):
    bits=word&0x3ffffff
    return (bits-(1<<26) if bits>>25 else bits)*4

def decode_rv_jal(word):
    value=((word>>31)<<20)|(((word>>21)&1023)<<1)|(((word>>20)&1)<<11)|(word&0xff000)
    return value-(1<<21) if value>>20 else value

def decode_rv_branch(word):
    value=((word>>31)<<12)|(((word>>25)&63)<<5)|(((word>>8)&15)<<1)|(((word>>7)&1)<<11)
    return value-(1<<13) if value>>12 else value


class InstructionRelocations(unittest.TestCase):
    def test_numeric_local_branches(self):
        x=asm("AMD64","1: jmp 1f\n.byte 0xcc\n1: je 1b\ncall 1b\n")
        self.assertEqual(x.artifact,bytes.fromhex("e901000000cc0f84faffffffe8f5ffffff"))
        self.assertFalse(x.relocations)
        a=asm("AArch64","1: b 1f\nbl 1b\n1: cbnz x9, 1b\nret\n")
        words=struct.unpack("<4I",a.artifact)
        self.assertEqual(words,(0x14000002,0x97ffffff,0xb5000009,0xd65f03c0))
        r=asm("RISCV64IM","1: jal x1,1f\nbeq x2,x3,1b\n1: bne x4,x5,1b\nret\n")
        words=struct.unpack("<4I",r.artifact)
        self.assertEqual([decode_rv_jal(words[0]),decode_rv_branch(words[1]),decode_rv_branch(words[2])],[8,-4,0])
        self.assertEqual(words[0]&0xfff,0xef)
        # Raw addresses honor target place and section alignment. These
        # displacements are invariant under a common nonzero image base.
        z=asm("AMD64","call 1f\n1: .byte 0xc3",base=0x10000)
        self.assertEqual(z.artifact,bytes.fromhex("e800000000c3"))
        i=asm("RISCV64IM","lla x9,@value\n.data\n.p2align 3\nvalue: .quad 5",base=0x20000)
        self.assertEqual(section(i),bytes.fromhex("9704000093848400"))
        # Page-relative address into a distinctly aligned section.
        p=asm("AArch64","adrp x9, value\nadd x9,x9,:lo12:value\n.data\n.p2align 12\nvalue: .quad 5",base=0x800000)
        self.assertEqual(section(p),bytes.fromhex("090000b029010091"))
    def test_elf_rows(self):
        x=asm("AMD64",".extern foo\ncall foo+3\njmp foo\nje foo\nleaq foo+2(%rip),%r9\n",format="elf",syntax="amd64-gas")
        self.assertEqual(section(x).hex(),"e800000000e9000000000f84000000004c8d0d00000000")
        self.assertEqual(rows(x),[(1,4,4,-1,"foo"),(6,4,4,-4,"foo"),(12,2,4,-4,"foo"),(19,2,4,-2,"foo")])
        a=asm("AArch64",".extern foo\nbl foo\nb foo\nb.ne foo\ncbnz x9,foo\ntbz x3,#12,foo\nadr x2,foo\nadrp x9,foo\nadd x9,x9,:lo12:foo\nldr x1,foo\n",format="elf",syntax="aarch64")
        self.assertEqual(section(a).hex(),"000000940000001401000054090000b50300603602000010090000902901009101000058")
        self.assertEqual([r.type for r in a.relocations],[283,282,280,280,279,274,275,277,273])
        self.assertEqual([r.offset for r in a.relocations],list(range(0,36,4)))
        r=asm("RISCV64IM",".extern foo\ncall foo\ntail foo\nj foo\nbeq x1,x2,foo\nlla x8,foo\n1: auipc x9,%pcrel_hi(foo)\naddi x9,x9,%pcrel_lo(1b)\nsd x2,%pcrel_lo(1b)(x9)\n",format="elf",syntax="riscv64im-gas")
        self.assertEqual([x.type for x in r.relocations],[19,19,17,16,23,24,23,24,25])
        self.assertEqual([x.width for x in r.relocations],[8,8,4,4,4,4,4,4,4])
        self.assertEqual([x.offset for x in r.relocations],[0,8,16,20,24,28,32,36,40])
        self.assertEqual(r.relocations[7].symbol,r.relocations[8].symbol)
        self.assertTrue(r.relocations[7].symbol.startswith("__aa_numeric_label_"))
        self.assertTrue(any(s.name==r.relocations[5].symbol and s.value==24 for s in r.symbols))
        # Same-section nonlocal symbols retain binding-sensitive relocations.
        g=asm("AMD64",".global foo\ncall foo\nfoo: .byte 0xc3",format="elf")
        self.assertEqual(len(g.relocations),1)
        loc=asm("AMD64","call foo\nfoo: .byte 0xc3",format="elf")
        self.assertFalse(loc.relocations)
        # All three RV profiles generate real relocation records.
        for profile in ("RISCV32","RISCV64"):
            q=asm(profile,".extern foo\njal foo",format="elf")
            self.assertEqual(rows(q),[(0,17,4,0,"foo")])
        if shutil.which("readelf"):
            with tempfile.TemporaryDirectory() as d:
                for name,result,expected in (("x",x,"R_X86_64_PLT32"),("a",a,"R_AARCH64_CALL26"),("r",r,"R_RISCV_PCREL_LO12_S")):
                    file=Path(d)/name;file.write_bytes(result.artifact)
                    self.assertIn(expected,run("readelf","-Wr",file))
    def test_reject_invalid(self):
        bad=[("AMD64","call 2147483648"),("AMD64","call -2147483649"),
             ("AArch64","b 134217728"),("AArch64","bl 2"),("AArch64","cbz x0,1048576"),
             ("AArch64","tbz x0,#64,4"),("AArch64","adrp x1,1"),
             ("RISCV64IM","beq x0,x1,4096"),("RISCV64IM","jal 1048576"),("RISCV64IM","jal 3"),
             ("RISCV64IM","call 2147483647"),("RISCV64IM","j 1f"),
             ("RISCV64IM","1: auipc x3,%pcrel_hi(value)\naddi x3,x4,%pcrel_lo(1b)\nvalue: .long 0"),
             ("RISCV64IM","1: addi x3,x4,0\naddi x3,x3,%pcrel_lo(1b)"),
             ("AArch64",".byte 0\nb 0")]
        for arch,source in bad:
            with self.subTest(arch=arch,source=source):
                with self.assertRaises(Error):asm(arch,source)
        with self.assertRaisesRegex(Error,"undeclared external"):asm("AMD64","call missing",format="elf")
        with self.assertRaisesRegex(Error,"not supported"):asm("AArch64",".extern foo\nb.ne foo",format="macho")
        with self.assertRaisesRegex(Error,"TargetIR"):asm("AMD64","call 0",format="tir")
        with self.assertRaisesRegex(Error,"zero implicit addend"):asm("AArch64",".extern foo\nbl foo+4",format="coff")
        # Same names cannot grant a custom dialect unreviewed parser forms.
        a=assembler("AMD64")
        from archasm.profiles import SyntaxProfile
        source='profile amd64-gas AMD64 {"register_prefix":"%","immediate_prefix":"$","fallback":true};'
        a.syntax=SyntaxProfile(source,a.db,a.native)
        with self.assertRaises(Error):a.assemble("call 0",preprocess=False)
    @unittest.skipUnless(shutil.which("as") and shutil.which("ld") and platform.machine() in ("x86_64","AMD64"),"requires native GNU AMD64 tools")
    def test_amd64_elf_execute(self):
        start=".global _start\n.extern f\n.extern value\n_start: call f\nmovl value(%rip),%edi\n.byte 0xb8,60,0,0,0,0x0f,5\n"
        callee=".global f\nf: .byte 0xc3\n.data\n.global value\nvalue: .long 42"
        with tempfile.TemporaryDirectory() as d:
            d=Path(d); a=d/"start.o";b=d/"callee.o"
            a.write_bytes(asm("AMD64",start,format="elf",syntax="amd64-gas").artifact)
            b.write_bytes(asm("AMD64",callee,format="elf").artifact)
            run("ld","-static","-e","_start","-o",d/"app",a,b)
            p=subprocess.run([d/"app"],check=False)
            self.assertEqual(p.returncode,42)
            # Native ArchLLD fixture runs when its build is available.
            if os.environ.get("ARCHASM_TEST_ARCHLLD"):
                run(os.environ["ARCHASM_TEST_ARCHLLD"],"--formats",Path(__file__).resolve().parents[2]/"ArchBFO/formats","link","-o",d/"native","--entry","_start",a,b)
                self.assertEqual(subprocess.run([d/"native"],check=False).returncode,42)
    def test_cross_link_against_assembler(self):
        cases=[("AArch64","aarch64-linux-gnu",(),".global _start\n.extern f\n.extern value\n_start: bl f\nadr x11,value\nadrp x9,value\nadd x9,x9,:lo12:value\nb.ne f\nret\n", "aarch64"),
               ("RISCV64IM","riscv64-linux-gnu",("-march=rv64im","-mabi=lp64","-mno-relax"),".global _start\n.extern f\n.extern value\n_start: call f\nlla x8,value\n1: auipc x9,%pcrel_hi(value)\naddi x9,x9,%pcrel_lo(1b)\nsd x2,%pcrel_lo(1b)(x9)\nj f\nret\n", "riscv64im-gas")]
        tested=0
        for arch,trip,flags,src,dialect in cases:
            as_,ld,objcopy=(shutil.which(trip+"-"+x) for x in ("as","ld","objcopy"))
            if not (as_ and ld and objcopy):continue
            tested+=1
            other=".global f\n.p2align 4\nf: ret\n.data\n.global value\nvalue: .quad 17\n"
            with self.subTest(arch=arch),tempfile.TemporaryDirectory() as d:
                d=Path(d);a=d/"a.o";b=d/"b.o";g=d/"g.o";h=d/"h.o"
                a.write_bytes(asm(arch,src,"elf",syntax=dialect).artifact)
                b.write_bytes(asm(arch,other,"elf",syntax=dialect).artifact)
                (d/"g.s").write_text(src);(d/"h.s").write_text(other)
                run(as_,*flags,"-o",g,d/"g.s");run(as_,*flags,"-o",h,d/"h.s")
                # Identical prescribed addresses remove section placement
                # differences between object producers. No linker relaxation.
                (d/"link.ld").write_text("SECTIONS { . = 0x10000; .text : { *(.text) } . = 0x12008; .data : { *(.data) } }")
                opts=["--no-relax"] if arch.startswith("RISCV") else []
                run(ld,*opts,"-T",d/"link.ld","-o",d/"a.elf",a,b);run(ld,*opts,"-T",d/"link.ld","-o",d/"g.elf",g,h)
                run(objcopy,"-O","binary","-j",".text",d/"a.elf",d/"a.bin");run(objcopy,"-O","binary","-j",".text",d/"g.elf",d/"g.bin")
                ours=(d/"a.bin").read_bytes();oracle=(d/"g.bin").read_bytes()
                # Each front object is instruction-exact; alignment fill in
                # the symbol-defining object's leading pad is producer policy.
                self.assertEqual(ours[:len(section(asm(arch,src,"elf",syntax=dialect)))],oracle[:len(section(asm(arch,src,"elf",syntax=dialect)))])
        if not tested:self.skipTest("cross GNU assemblers/linkers unavailable")
    def test_coff_macho_relocs_and_optional_link(self):
        for format in ("coff","macho"):
            for arch,source,other,types in (("AMD64",".global _start\n.extern _foo\n.extern _data\n_start: call _foo\nlea rax,[rip+_data+2]\n.byte 0xc3",".global _foo\n_foo: .byte 0xc3\n.global _data\n.data\n_data: .quad 42",[4,4] if format=="coff" else [2,1]),
                    ("AArch64",".global _start\n.extern _foo\n.extern _data\n_start: bl _foo\nadrp x9,_data\nadd x9,x9,:lo12:_data\nret",".global _foo\n_foo: ret\n.global _data\n.data\n_data: .quad 42",[3,4,6] if format=="coff" else [2,3,4])):
                with self.subTest(format=format,arch=arch),tempfile.TemporaryDirectory() as d:
                    d=Path(d);a=d/"a.o";b=d/"b.o"
                    result=asm(arch,source,format);a.write_bytes(result.artifact);b.write_bytes(asm(arch,other,format).artifact)
                    self.assertEqual([r.type for r in result.relocations],types)
                    if format=="coff":
                        # independent COFF section/relocation records, not the
                        # assembly manifest or the ArchBFO decoder.
                        off=struct.unpack_from("<I",result.artifact,20+24)[0]
                        actual=[struct.unpack_from("<IIH",result.artifact,off+10*i)[2] for i in range(len(types))]
                        self.assertEqual(actual,types)
                        if tool("lld-link"):
                            run(tool("lld-link"),"/entry:_start","/subsystem:console","/nodefaultlib","/machine:"+("X64" if arch=="AMD64" else "ARM64"),"/out:"+str(d/"app"),a,b)
                            self.assertTrue((d/"app").read_bytes().startswith(b"MZ"))
                    else:
                        # Mach-O segment command starts at 32; first Section
                        # starts after the 72-byte LC_SEGMENT_64 header.
                        off=struct.unpack_from("<I",result.artifact,32+72+56)[0]
                        fields=[struct.unpack_from("<II",result.artifact,off+8*i)[1] for i in range(len(types))]
                        self.assertEqual([f>>28 for f in fields],types[::-1]);self.assertTrue(all((f>>27)&1 for f in fields))
                        self.assertTrue(all((f>>25)&3==2 for f in fields))
                        if tool("ld64.lld"):
                            run(tool("ld64.lld"),"-arch",("x86_64" if arch=="AMD64" else "arm64"),"-platform_version","macos","11.0","11.0","-e","_start","-o",d/"app",a,b)
                            self.assertTrue((d/"app").read_bytes().startswith(b"\xcf\xfa\xed\xfe"))
                    if tool("llvm-readobj"):
                        report=run(tool("llvm-readobj"),"--relocations",a)
                        self.assertIn({("coff","AMD64"):"IMAGE_REL_AMD64_REL32",("coff","AArch64"):"IMAGE_REL_ARM64_BRANCH26",("macho","AMD64"):"X86_64_RELOC_BRANCH",("macho","AArch64"):"ARM64_RELOC_BRANCH26"}[format,arch],report)

if __name__=="__main__":unittest.main()
