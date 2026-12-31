import json
import random
import subprocess
import sys
import tempfile
from pathlib import Path
from archcompute import Engine, Options
from archcompute.targets import add_archml_riscv, generate_archbe_rtl, add_archbe_rtl

spec=Path(sys.argv[1]).resolve()
rng=random.Random(920)
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)/"rtl"
    generate_archbe_rtl(spec,root)
    manifest=json.loads((root/"RTLManifest.json").read_text())
    target=manifest["targets"][0]["c99"]
    library=Path(tmp)/"rtl.so"
    subprocess.run([sys.argv[2],"-std=c99","-Wall","-Wextra","-pedantic","-fPIC","-shared",
                    str(root/target["source"]),"-o",str(library)],check=True)
    with Engine() as e:
        add_archml_riscv(e,spec)
        add_archbe_rtl(e,spec,library,target["prefix"])
        n=37
        a=[rng.randrange(2**32) for i in range(n)]
        b=[rng.randrange(2**32) for i in range(n)]
        for op, fn in {"add":lambda x,y:x+y,"sub":lambda x,y:x-y,"mul":lambda x,y:x*y,
                       "and":lambda x,y:x&y,"or":lambda x,y:x|y,"xor":lambda x,y:x^y}.items():
            text=f"computeir 1\ninput a u32 {n}\ninput b u32 {n}\nlet c {op} a b\noutput c\n"
            expected=tuple(fn(x,y)&0xffffffff for x,y in zip(a,b))
            for resource in ["cpu.scalar","archml.rv64im","archbe.rv64im"]:
                out=e.run(text,{"a":a,"b":b},Options(only_resource=resource))["outputs"]["c"][1]
                assert out==expected,(op,resource)
print("666 real scalar/ArchML/ArchBE generated C99 differential lanes passed")
