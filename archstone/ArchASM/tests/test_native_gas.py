"""Independent GNU binutils 2.44 goldens for the reviewed GAS supplements."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from archasm.amd64_gas import encode_gas as amd64
from archasm.aarch64_gas import encode_gas as aarch64
from archasm.riscv_gas import encode_gas as riscv

VECTORS = json.loads(Path(__file__).with_name('native_gas_vectors.json').read_text())
ENCODERS = {"AMD64": amd64, "AArch64": aarch64, "RISCV64IM": lambda s:riscv(s,has_m=True)}


class NativeGAS(unittest.TestCase):
    def test_pinned_oracle_vectors(self):
        for target, vectors in VECTORS.items():
            for source, expected in vectors.items():
                with self.subTest(target=target, source=source):
                    self.assertEqual(ENCODERS[target](source).hex(), expected)

    def test_independent_assemblers_if_available(self):
        # Group all instructions into one file per architecture so that sizes,
        # prefixes and field encodings remain independently reproducible.
        targets={"AMD64": (["as","--64"],"objcopy",".text\n"),
                 "AArch64": (["aarch64-linux-gnu-as"],"aarch64-linux-gnu-objcopy",".text\n"),
                 "RISCV64IM": (["riscv64-linux-gnu-as","-march=rv64im","-mabi=lp64"],"riscv64-linux-gnu-objcopy",".text\n.option norvc\n.option norelax\n")}
        for target,(assembler,objcopy,header) in targets.items():
            with self.subTest(target=target):
                if not shutil.which(assembler[0]) or not shutil.which(objcopy):
                    continue
                cases=VECTORS[target]
                with tempfile.TemporaryDirectory() as temp:
                    root=Path(temp); source=root/"test.s"; obj=root/"test.o"; raw=root/"test.bin"
                    source.write_text(header+"\n".join(cases)+"\n")
                    subprocess.run([*assembler,"-o",obj,source],check=True,capture_output=True,timeout=30)
                    subprocess.run([objcopy,"-O","binary","-j",".text",obj,raw],check=True,capture_output=True,timeout=30)
                    self.assertEqual(raw.read_bytes(),b"".join(ENCODERS[target](s) for s in cases))

    def test_reject_invalid_widths_and_features(self):
        for data in ("movq %eax,%rax","movq $0x100000000,%rax","movq %r16, %rax",
                     "movq %rax,2147483648(%rbp)","shlq $256,%rax","addq $0xffffffff,%rax",
                     "movw %rax, (%rax)","addq %xmm0,%rax", "testq %al,%rax"):
            with self.subTest(data=data), self.assertRaises(ValueError):
                amd64(data)
        for data in ("add x0,w1,x2","add sp,xzr,#0","add x1,x2,#4096","ldr x1,[x0,#3]",
                     "str x1,[xzr]","movz x1,#65536","movz w2,#1,lsl #32","fadd d0,s1,d2",
                     "lsl x0,x1,#64","eor x0,x1,#0"):
            with self.subTest(data=data),self.assertRaises(ValueError):
                aarch64(data)
        for data in ("mul x1,x2,x3","sd x2,2048(x1)","addi x0,x0,-2049","slli x1,x0,64","lh x32,0(x1)"):
            with self.subTest(data=data),self.assertRaises(ValueError):
                riscv(data)
        with self.assertRaises(ValueError): riscv("ld x1,0(x2)",xlen=32)
        with self.assertRaises(ValueError): riscv("slli x1,x0,32",xlen=32)
        self.assertIsNone(amd64("leaq thing(%rip),%rax"))
        self.assertIsNone(aarch64('add x9,x9,:lo12:"thing"'))
        self.assertIsNone(riscv("auipc x1,%pcrel_hi(thing)"))

if __name__ == "__main__": unittest.main()
