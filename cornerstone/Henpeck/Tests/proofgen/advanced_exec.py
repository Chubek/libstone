#!/usr/bin/env python3
"""Independent execution of generated group folds and checked Python words."""
import importlib.util
import pathlib
import random
import subprocess
import sys
import tempfile


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def main():
    executable, compiler, firestone = sys.argv[1:4]
    with tempfile.TemporaryDirectory(prefix="proofgen-advanced-") as temp:
        d = pathlib.Path(temp)
        subprocess.run([executable, str(d)], check=True)
        g = load("proofgen_group", d / "group.py")
        w = load("proofgen_word", d / "word.py")
        for i in range(128):
            assert g.hp_entry(i) == i + 3
        rng = random.Random(1385)
        mask = (1 << 64) - 1
        for a, b in [(0, 0), (mask, 1), (mask, mask), (1 << 63, 1 << 63)] + [
            (rng.getrandbits(64), rng.getrandbits(64)) for _ in range(4096)
        ]:
            assert w.proofgen_entry(a, b) == ((((a + b) & mask) << 3) ^ (~a)) & mask
        for a in [-1, 1 << 64, True, 0.1]:
            try:
                w.proofgen_entry(a, 0)
            except ValueError:
                pass
            else:
                raise AssertionError("invalid Python BV64 argument accepted")
        (d / "run.cpp").write_text('''#include "group.cpp"
int main(){for(int i=0;i<128;++i){auto out=hp_entry({hp::Value::integer(hp::Int(i))});
if(out.num!=hp::Int(i+3))return 1;}return 0;}
''')
        subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Wpedantic", "-Werror", "-I" + firestone,
                        str(d / "run.cpp"), "-o", str(d / "run")], check=True)
        subprocess.run([str(d / "run")], check=True)
        if len(sys.argv) > 4:
            cli = sys.argv[4]
            output = d / "memory-out"
            subprocess.run([cli, "memory-native", str(d / "memory.hpmem"), "--out", str(output)], check=True)
            subprocess.run([cli, "memory-replay", str(d / "memory.hpmem"), str(output)], check=True)
            code = output / "machine.bin"
            data = bytearray(code.read_bytes()); data[0] ^= 1; code.write_bytes(data)
            assert subprocess.run([cli, "memory-replay", str(d / "memory.hpmem"), str(output)]).returncode != 0
        print("Python and C++ group folds: 128 each; Python BV64: 4100 executions" + ("; native memory CLI checked" if len(sys.argv) > 4 else ""))


if __name__ == "__main__":
    main()
