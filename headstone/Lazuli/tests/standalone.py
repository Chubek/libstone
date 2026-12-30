#!/usr/bin/env python3
"""Relocate generated single header and compile/link two independent TUs."""
import pathlib
import shutil
import subprocess
import sys
import tempfile

header = pathlib.Path(sys.argv[1]).resolve()
compiler = sys.argv[2]
with tempfile.TemporaryDirectory() as d:
    work = pathlib.Path(d)
    shutil.copyfile(header, work/"Lazuli.hpp")
    (work/"a.cpp").write_text('#include "Lazuli.hpp"\nint other(){auto vm=lazuli::make_interpreter();return int(vm->eval("6*7").as_int());}\n')
    (work/"b.cpp").write_text('#include "Lazuli.hpp"\nint other(); int main(){auto vm=lazuli::make_interpreter();return other()==42&&vm->eval("2+3").as_int()==5?0:1;}\n')
    for src in ("a","b"):
        subprocess.run([compiler,"-std=c++20","-O0","-g0","-I",str(work),"-c",str(work/(src+".cpp")),"-o",str(work/(src+".o"))],check=True)
    subprocess.run([compiler,str(work/"a.o"),str(work/"b.o"),"-o",str(work/"program")],check=True)
    subprocess.run([str(work/"program")],check=True)
print("Relocated standalone header: independent translation units passed")
