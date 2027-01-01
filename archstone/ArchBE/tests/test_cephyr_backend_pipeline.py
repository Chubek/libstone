"""Generated C-facing ArchBE -> ArchASM -> ELF -> actual native execution.

Set ARCHBE_TEST_ARCHASM and ARCHBE_TEST_ARCHLLD to the built executables.
Cross links use GNU binutils purely as independent validation until ArchLLD
has non-AMD64 executable providers; the object bytes always come from ArchASM.
"""
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile
import unittest
from archml.compiler import compile_file
from archbe.irgen import generate_ir, write_generated_directory
from archbe.irgen.api import dispatch
from archml.api import ArchMLError

ROOT=Path(__file__).resolve().parents[2]
SPECS={"AMD64":"amd64/root.arch","AArch64":"aarch64/root.arch",
       "RISCV64IM":"riscv/rv64im.arch","RISCV64":"riscv/rv64i.arch"}
MIR="""archml-mir 1
module 1 1 0
function compile_store_call i64 2 3 1 0
types i64 ptr i64
block 0 2
params
call 2 increment 1 0
store 1 2 0
ret 2
import increment i64 1 i64
end
"""
DRIVERS={"AMD64": '''.text
.global _start
.extern compile_store_call
_start:
    movq $41, %rdi
    leaq result(%rip), %rsi
    call compile_store_call
    cmpq $42, %rax
    jne failure
    movq result(%rip), %rax
    cmpq $42, %rax
    jne failure
    movq %rax,%rdi
    movl $60,%eax
    syscall
failure:
    movl $1,%edi
    movl $60,%eax
    syscall
.global increment
increment:
    movq %rdi,%rax
    addq $1,%rax
    ret
.data
result: .quad 0
''',"AArch64": '''.text
.global _start
.extern compile_store_call
_start:
    movz x0,#41
    adrp x1, result
    add x1,x1,:lo12:result
    bl compile_store_call
    cmp x0,#42
    b.ne failure
    adrp x1,result
    add x1,x1,:lo12:result
    ldr x0,[x1]
    cmp x0,#42
    b.ne failure
    movz x8,#93
    svc #0
failure:
    movz x0,#1
    movz x8,#93
    svc #0
.global increment
increment:
    add x0,x0,#1
    ret
.data
result: .quad 0
''',"RISCV64IM": '''.text
.global _start
.extern compile_store_call
_start:
    addi x10,x0,41
    lla x11,result
    call compile_store_call
    addi x5,x0,42
    bne x10,x5,failure
    lla x6,result
    ld x10,0(x6)
    bne x10,x5,failure
    addi x17,x0,93
    ecall
failure:
    addi x10,x0,1
    addi x17,x0,93
    ecall
.global increment
increment:
    addi x10,x10,1
    ret
.data
result: .quad 0
'''}
DRIVERS["RISCV64"]=DRIVERS["RISCV64IM"]


def run_ok(*args, data=None, timeout=120):
    p=subprocess.run(args,input=data,capture_output=True,timeout=timeout)
    if p.returncode:
        raise AssertionError((tuple(map(str,args)),p.returncode,p.stdout[-3000:],p.stderr[-3000:]))
    return p.stdout


class CephyrBackendPipeline(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.asm=os.environ.get("ARCHBE_TEST_ARCHASM")
        cls.lld=os.environ.get("ARCHBE_TEST_ARCHLLD")
        if not cls.asm or not cls.lld:
            raise unittest.SkipTest("set ARCHBE_TEST_ARCHASM and ARCHBE_TEST_ARCHLLD")
        cls.cmake=shutil.which("cmake"); cls.cc=shutil.which("cc")
        if not cls.cmake or not cls.cc:
            raise unittest.SkipTest("C99 compiler and CMake required")

    def cli(self, *args):
        return run_ok(sys.executable,"-m","archbe",*args)

    def test_native_toolchain(self):
        with tempfile.TemporaryDirectory(prefix="cephyr-native-") as temp:
            work=Path(temp)
            for target, spec in SPECS.items():
                with self.subTest(target=target):
                    root=work/target; root.mkdir(); generated=root/"generated"; build=root/"build"
                    files=generate_ir("typed-tac",[compile_file(ROOT/"ArchML/stdspec"/spec)],
                                      options={"profile":"native","oracle":False,"translate_tool":False})
                    write_generated_directory(files,generated)
                    run_ok(self.cmake,"-S",generated,"-B",build,"-DCMAKE_C_FLAGS=-Wall -Wextra -Werror -pedantic-errors")
                    run_ok(self.cmake,"--build",build,"--parallel","2", timeout=180)
                    example=ROOT/"ArchBE/examples/c_scalar_native.c"
                    compiler=root/"build-c-scalar"
                    run_ok(self.cc,"-std=c99","-Wall","-Wextra","-Werror","-pedantic-errors","-I",generated,
                           example,build/"libarchml_typed_tac_backend.a",build/"libarchml_typed_tac_ir.a",build/"libarchml_backend.a","-o",compiler)
                    source=root/"c-scalar.s"; raw=run_ok(compiler); source.write_bytes(raw)
                    self.assertIn(b".extern increment", raw)
                    caller=root/"caller.o"
                    self.cli("native-assemble",source,"--target",target,"--assembler",self.asm,"-o",caller)
                    driver=root/"start.s"; driver.write_text(DRIVERS[target]); driver_obj=root/"start.o"
                    # The Python SDK export and the CLI invoke the same implementation.
                    dispatch("assemble_gas",self.asm,driver,driver_obj,target=target)
                    result=root/"linked"
                    self.link_and_execute(target,caller,driver_obj,result)
                    # Runtime MachineIR through the native-object CLI must take
                    # the same route, with no GNU/LLVM assembler delegation.
                    mir=root/"caller.mir"; mir.write_text(MIR); mir_obj=root/"mir.o"
                    self.cli("native-object",mir,"--backend",build/"archml-backend","--assembler",self.asm,
                             "--assembler-flavor","archasm","--target",target,"-o",mir_obj)
                    self.link_and_execute(target,mir_obj,driver_obj,root/"mir-linked")
                    saved=mir_obj.read_bytes()
                    with self.assertRaises(ArchMLError):
                        dispatch("assemble_object",build/"archml-backend",self.asm,"archasm",mir,mir_obj,
                                 target="AMD64" if target!="AMD64" else "AArch64")
                    self.assertEqual(mir_obj.read_bytes(),saved)
                    source.write_text('.option pic\n.text\n')
                    with self.assertRaises(ArchMLError): dispatch("assemble_gas",self.asm,source,mir_obj,target=target)
                    self.assertEqual(mir_obj.read_bytes(),saved)

    def link_and_execute(self,target,caller,driver,result):
        if target=="AMD64":
            self.cli("native-link",caller,driver,"--target",target,"--linker",self.lld,"--linker-flavor","archlld",
                     "--formats",ROOT/"ArchBFO/formats","-o",result)
            if platform.system()=="Linux" and platform.machine() in ("x86_64","AMD64"):
                self.assertEqual(subprocess.run([result],capture_output=True,timeout=15).returncode,42)
        else:
            stem="aarch64" if target=="AArch64" else "riscv64"
            ld=shutil.which(stem+"-linux-gnu-ld"); qemu=shutil.which("qemu-"+stem)
            if not ld or not qemu:
                if os.environ.get("ARCHBE_REQUIRE_CROSS") == "1": self.fail("missing cross linker/emulator: "+stem)
                return
            run_ok(ld,"-e","_start","-o",result,caller,driver)
            args=[qemu]
            if target=="RISCV64": args += ["-cpu","rv64,m=false"]
            self.assertEqual(subprocess.run([*args,result],capture_output=True,timeout=15).returncode,42)


if __name__=="__main__": unittest.main()
