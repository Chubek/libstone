import pathlib
import subprocess
import sys
import tempfile
import random

cli = str(pathlib.Path(sys.argv[1]).resolve())
cc = sys.argv[2] if len(sys.argv) > 2 else "cc"


def cmd(*args, **kwargs):
    return subprocess.check_output(args, text=True, **kwargs)


example = "examples/sum.seq"
assert cmd(cli, "run", example, "sum", "10").strip() == "55"
assert cmd(cli, "verify", example).strip() == "verified"
assert "slots=" in cmd(cli, "schedule", "c", example)
assert "std.meta.send" in cmd(cli, "libraries")
assert subprocess.run([cli, "verify", "-"], input="bad", text=True, capture_output=True).returncode
source = pathlib.Path(example).read_bytes()
for data in [source + b"\0bad", b"\0" + source]:
    result = subprocess.run([cli, "verify", "-"], input=data, capture_output=True)
    assert result.returncode and b"NUL" in result.stderr
for args in [("run", example, "sum 10"), ("run", example, "sum", "1 2"),
             ("compile", "c\nbad", example)]:
    assert subprocess.run([cli, *args], capture_output=True).returncode
if pathlib.Path("/dev/full").exists():
    with open("/dev/full", "wb") as full:
        for args in [("verify", example), ("--help",), ("--version",), ("targets",)]:
            assert subprocess.run([cli, *args], stdout=full,
                                  stderr=subprocess.PIPE).returncode
with tempfile.TemporaryDirectory() as root:
    root = pathlib.Path(root)
    c = root / "gen.c"
    py = root / "gen.py"
    c.write_text(cmd(cli, "compile", "c", example) + """
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
    unsigned long n = strtoul(argv[1], 0, 10);
    (void)argc;
    printf("%lu %lu %lu %lu\\n", seq_sum(n), seq_resource(n), seq_constant(), seq_wrap(n));
    return 0;
}
""")
    py.write_text(cmd(cli, "compile", "python", example) + """
if __name__ == '__main__':
    import sys
    n = int(sys.argv[1])
    print(seq_sum(n), seq_resource(n), seq_constant(), seq_wrap(n))
""")
    exe = str(root / "gen")
    subprocess.check_call([cc, "-std=c89", "-pedantic-errors", str(c), "-o", exe])
    rng = random.Random(7)
    for n in [0, 1, 10, 100, *(rng.randrange(100) for _ in range(10))]:
        expected = " ".join(cmd(cli, "run", example, name, *args).strip()
                            for name, args in [("sum", [str(n)]), ("resource", [str(n)]),
                                               ("constant", []), ("wrap", [str(n)])])
        assert cmd(exe, str(n)).strip() == expected
        assert cmd(sys.executable, str(py), str(n)).strip() == expected
    # Test interop across the two source targets with real foreign modules.
    src = root / "external.seq"
    src.write_text("sequent 1\nextern twice u32 double_native custom double_native u32\nfunc f u32\njoin entry x:u32\ncut call.twice x -> y:u32\nreturn y\nend\n")
    c.write_text(cmd(cli, "compile", "c", str(src)) + "\nunsigned long double_native(unsigned long x){return x*2UL;}\nint main(void){return seq_f(21UL)==42UL?0:1;}\n")
    subprocess.check_call([cc, "-std=c89", "-pedantic-errors", str(c), "-o", exe])
    subprocess.check_call([exe])
    (root / "custom.py").write_text("def double_native(x): return x*2\n")
    py.write_text(cmd(cli, "compile", "python", str(src)) + "\nassert seq_f(21)==42\n")
    subprocess.check_call([sys.executable, str(py)])
print("C89 / Python / interpreter differential tests passed")
