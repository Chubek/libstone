import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
binary, cc, driver, lto = sys.argv[1:]

def run(*args, expected=0):
    p = subprocess.run(args, capture_output=True, timeout=60)
    assert p.returncode == expected, (args,p.returncode,p.stdout,p.stderr)
    return p

with tempfile.TemporaryDirectory() as work:
    os.chdir(work)
    pathlib.Path("library.c").write_text("_Thread_local int val=42; int answer(void){return val;}")
    run(cc,"-fPIC","-c","library.c")
    run(binary,"link-plugin",driver,"shared","-","libanswer.so","library.o","--",cc)
    pathlib.Path("main.c").write_text("extern int answer(void); int main(void){return answer();}")
    run(cc,"-fPIE","-c","main.c")
    run(binary,"link-plugin",driver,"pie","-","program","main.o","./libanswer.so","--",cc,"-Wl,-rpath,$ORIGIN")
    run("./program",expected=42)
    # Host driver also supports real GNU linker options and COMDAT.
    pathlib.Path("one.S").write_text(".section .text.pick,\"axG\",@progbits,pick,comdat\n.globl pick\npick: mov $42,%eax\nret\n.section .note.GNU-stack,\"\",@progbits\n")
    pathlib.Path("two.S").write_text(pathlib.Path("one.S").read_text())
    pathlib.Path("pick.c").write_text("int pick(void); int main(void){return pick();}")
    run(cc,"-c","one.S"); run(cc,"-c","two.S"); run(cc,"-c","pick.c")
    run(binary,"link-plugin",driver,"exec","-","comdat","pick.o","one.o","two.o","--",cc,"-Wl,--gc-sections")
    run("./comdat",expected=42)
    # The plugin stages outputs and leaves an old output intact after failure.
    pathlib.Path("old").write_bytes(b"keep")
    run(binary,"link-plugin",driver,"static","_start","old","missing.o","--",cc,expected=1)
    assert pathlib.Path("old").read_bytes()==b"keep"
    assert not list(pathlib.Path(".").glob(".objchain-plugin-*"))
    # GCC is required for this particular sample. Test real slim LTO inputs.
    gcc=shutil.which("gcc")
    if gcc is None:
        sys.exit(77)
    pathlib.Path("a.c").write_text("extern int twice(int); int answer(void){return twice(21);}")
    pathlib.Path("b.c").write_text("int twice(int x){return x*2;}")
    pathlib.Path("start.S").write_text(".global _start\n.text\n_start: call answer\nmov %eax,%edi\nmov $60,%eax\nsyscall\n.section .note.GNU-stack,\"\",@progbits\n")
    for f in ("a.c","b.c"):
        run(gcc,"-flto","-fno-fat-lto-objects","-fno-pie","-O2","-c",f)
    run(gcc,"-c","start.S")
    run(binary,"link-rel","bad.o","a.o",expected=1)
    assert not pathlib.Path("bad.o").exists()
    run(binary,"link-plugin",lto,"rel","-","optimized.o","a.o","b.o","--",gcc,"-O2")
    assert b".gnu.lto_" not in run("readelf","-SW","optimized.o").stdout
    run(binary,"link-static","_start","native","start.o","optimized.o")
    run("./native",expected=42)
    run(binary,"link-plugin",lto,"static","_start","native2","start.o","a.o","b.o","--",gcc,"-O2")
    run("./native2",expected=42)
