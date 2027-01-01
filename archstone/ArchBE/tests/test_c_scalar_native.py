"""Exercise the C scalar SDK through generated native C99 backend providers."""
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile
import unittest

from archml.compiler import compile_file
from archbe.irgen import generate_ir, write_generated_directory

HERE = Path(__file__).resolve().parent
STDSPEC = HERE.parent.parent / "ArchML" / "stdspec"
TARGETS = {"amd64": "amd64/root.arch", "aarch64": "aarch64/root.arch",
           "rv64i": "riscv/rv64i.arch", "rv64im": "riscv/rv64im.arch"}
AMD64_HARNESS = r"""
#include <assert.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
extern int32_t c_scalar_probe(int32_t,uint32_t,uint8_t*,_Bool);
extern uint64_t c_scalar_storage(int16_t);
extern int32_t c_scalar_math(int32_t,int32_t);
extern double c_scalar_float(double,float,int32_t);
extern uint64_t c_scalar_global;
int32_t c_scalar_helper(int32_t a, int32_t b) { return a+b; }
int main(void) {
  unsigned count=0;
  for (int a=-100;a<=100;++a) for (unsigned i=0;i<256;i+=7) {
    uint8_t bytes[]={99,(uint8_t)i,77};
    assert(c_scalar_probe(a,0xfffffff0,bytes,1)==((a+(uint8_t)(i+17))^(int)i));
    assert(bytes[0]==99 && bytes[1]==(uint8_t)(i+17) && bytes[2]==77);
    uint8_t old=bytes[1];
    assert(c_scalar_probe(a,0xfffffff0,bytes,0)==((a-16)^old));
    assert(bytes[1]==240);
    assert(c_scalar_storage((int16_t)a)==(uint64_t)(int64_t)a && c_scalar_global==(uint64_t)(int64_t)a);
    for (int b=-7;b<=7;++b) if(b) {
      assert(c_scalar_math(a,b)==((a/b+a%b)^(a>>3))); ++count;
    }
    assert(c_scalar_float(1.5,2.25f,a)==3.75+a);
  }
  printf("%u C scalar arithmetic differential cases\n", count);
}
"""

RV64_HARNESS = """
.text
.globl _start
.globl c_scalar_helper
c_scalar_helper:
  addw a0,a0,a1
  ret
_start:
  li a0,-15
  li a1,-16
  la a2,buf
  li a3,1
  call c_scalar_probe
  li t0,{-15 + 11 ^ 250}
  bne a0,t0,failed
  la t1,buf
  lbu t2,1(t1)
  li t0,11
  bne t2,t0,failed
  li a0,5
  li a1,-16
  la a2,buf
  li a3,0
  call c_scalar_probe
  li t0,{5 - 16 ^ 11}
  bne a0,t0,failed
  la t1,buf
  lbu t2,1(t1)
  li t0,240
  bne t2,t0,failed
  li a0,-2
  call c_scalar_storage
  li t0,-2
  bne a0,t0,failed
  la t1,c_scalar_global
  ld t2,0(t1)
  bne t2,t0,failed
  li a0,-23
  li a1,5
  call c_scalar_math
  li t0,{-7 ^ -3}
  bne a0,t0,failed
  li a0,0x3ff8000000000000
  li a1,0x40100000
  li a2,-3
  call c_scalar_float
  li t0,0x3fe8000000000000
  bne a0,t0,failed
  li a0,0
  j exit
failed:
  li a0,1
exit:
  li a7,93
  ecall
.data
buf: .byte 99,250,77
"""
# Independent hardware-FP *test* helpers with the explicit soft LP64
# runtime calling convention. The generated caller itself contains no F/D.
# Deployments on machines without F/D must supply an actual software runtime.
RV64_HELPERS = """
.text
.globl __extendsfdf2
__extendsfdf2:
  fmv.w.x ft0,a0
  fcvt.d.s ft0,ft0
  fmv.x.d a0,ft0
  ret
.globl __floatdidf
__floatdidf:
  fcvt.d.l ft0,a0
  fmv.x.d a0,ft0
  ret
.globl __adddf3
__adddf3:
  fmv.d.x ft0,a0
  fmv.d.x ft1,a1
  fadd.d ft0,ft0,ft1
  fmv.x.d a0,ft0
  ret
"""
# Format numeric expectations without introducing literal arithmetic into assembly.
RV64_HARNESS = (RV64_HARNESS.replace("{-15 + 11 ^ 250}", str((-15+11)^250))
                .replace("{5 - 16 ^ 11}",str((5-16)^11)).replace("{-7 ^ -3}",str(-7^-3)))
# addw is base RV64I. AAPCS compares w0 as only low 32 bits are significant.
A64_HARNESS = """
.text
.globl _start
.globl c_scalar_helper
c_scalar_helper:
  add w0,w0,w1
  ret
_start:
  mov w0,#-15
  mov w1,#-16
  adrp x2,buf
  add x2,x2,:lo12:buf
  mov w3,#1
  bl c_scalar_probe
  mov w9,#{-15 + 11 ^ 250}
  cmp w0,w9
  b.ne failed
  adrp x9,buf
  add x9,x9,:lo12:buf
  ldrb w10,[x9,#1]
  cmp w10,#11
  b.ne failed
  mov w0,#5
  mov w1,#-16
  adrp x2,buf
  add x2,x2,:lo12:buf
  mov w3,#0
  bl c_scalar_probe
  mov w9,#{5 - 16 ^ 11}
  cmp w0,w9
  b.ne failed
  adrp x9,buf
  add x9,x9,:lo12:buf
  ldrb w10,[x9,#1]
  cmp w10,#240
  b.ne failed
  mov w0,#-2
  bl c_scalar_storage
  mov x9,#-2
  cmp x0,x9
  b.ne failed
  adrp x10,c_scalar_global
  add x10,x10,:lo12:c_scalar_global
  ldr x10,[x10]
  cmp x9,x10
  b.ne failed
  mov w0,#-23
  mov w1,#5
  bl c_scalar_math
  cmp w0,#{-7 ^ -3}
  b.ne failed
  fmov d0,#1.5
  fmov s1,#2.25
  mov w0,#-3
  bl c_scalar_float
  fmov d1,#0.75
  fcmp d0,d1
  b.ne failed
  mov x0,#0
  b exit
failed:
  mov x0,#1
exit:
  mov x8,#93
  svc #0
.data
buf: .byte 99,250,77
"""
A64_HARNESS = (A64_HARNESS.replace("{-15 + 11 ^ 250}", str((-15+11)^250))
               .replace("{5 - 16 ^ 11}",str((5-16)^11)).replace("{-7 ^ -3}",str(-7^-3)))


class CScalarNative(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not (shutil.which("cc") and shutil.which("cmake")):
            raise unittest.SkipTest("C99 compiler and CMake required")
        cls.tmp = tempfile.TemporaryDirectory(prefix="archbe-c-scalar-")
        cls.addClassCleanup(cls.tmp.cleanup)
        cls.root = Path(cls.tmp.name)
        cls.drivers = {}
        for target, path in TARGETS.items():
            gen = cls.root / target
            files = generate_ir("typed-tac", [compile_file(STDSPEC / path)],
                                options={"profile": "native", "oracle": False})
            write_generated_directory(files, gen)
            build = gen / "build"
            cls.run_ok("cmake", "-S", gen, "-B", build,
                       "-DCMAKE_C_FLAGS=-Wall -Wextra -Werror -pedantic-errors")
            cls.run_ok("cmake", "--build", build, "--parallel", "2")
            driver = gen / "produce"
            cls.run_ok("cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-pedantic-errors", "-I", gen,
                       HERE / "c_scalar_native_driver.c", build / "libarchml_typed_tac_backend.a",
                       build / "libarchml_typed_tac_ir.a", build / "libarchml_backend.a", "-o", driver)
            cls.drivers[target] = driver
            for name in ("probe", "storage", "math", "float"):
                assembly = cls.run_ok(driver, name)
                (gen / (name + ".s")).write_bytes(assembly)
                assert b".globl c_scalar_" in assembly, (target, name)

    @staticmethod
    def run_ok(*args):
        result = subprocess.run(args, capture_output=True, timeout=90)
        if result.returncode:
            raise AssertionError((args, result.returncode, result.stdout, result.stderr))
        return result.stdout

    def test_real_amd64_c_abi(self):
        if platform.machine().lower() not in ("amd64", "x86_64") or not os.sys.platform.startswith("linux"):
            self.skipTest("AMD64 ELF host required")
        gen = self.root / "amd64"
        harness = gen / "test.c"
        harness.write_text(AMD64_HARNESS)
        exe = gen / "test"
        self.run_ok("cc", "-O2", "-std=c99", harness, *gen.glob("*.s"), "-o", exe)
        self.assertIn(b"104118", self.run_ok(exe))

    def test_riscv_both_profiles_and_aarch64(self):
        # Cross-tool absence is a genuine optional execution skip; providers
        # are always generated and tested as host SDK binaries in setUpClass.
        for target, arch, harness_text in (("rv64i", "riscv64", RV64_HARNESS),
                                             ("rv64im", "riscv64", RV64_HARNESS),
                                             ("aarch64", "aarch64", A64_HARNESS)):
            with self.subTest(target=target):
                assembler = shutil.which(arch+"-linux-gnu-as")
                linker = shutil.which(arch+"-linux-gnu-ld")
                qemu = shutil.which("qemu-"+arch)
                if not (assembler and linker and qemu):
                    self.skipTest("GNU cross assembler/linker and QEMU required")
                gen = self.root / target
                harness = gen / "harness.s"
                harness.write_text(harness_text)
                objects = []
                if arch == "riscv64":
                    helper = gen / "helper.s"
                    helper.write_text(RV64_HELPERS)
                aflags = ("-march="+target,"-mabi=lp64") if arch == "riscv64" else ()
                for src in gen.glob("*.s"):
                    obj = src.with_suffix(".o")
                    actual_flags = ("-march="+target+"fd", "-mabi=lp64") if src.name == "helper.s" else aflags
                    self.run_ok(assembler, *actual_flags, "-o", obj, src)
                    objects.append(obj)
                exe = gen / "guest"
                self.run_ok(linker, "--no-relax", "-static", "-e", "_start", "-o", exe, *objects)
                self.run_ok(qemu, *(('-cpu','rv64,m=false') if target == 'rv64i' else ()), exe)


if __name__ == "__main__":
    unittest.main()
