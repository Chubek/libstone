"""Backend regressions; run with python3 tests/worker3_backends.py /path/to/seqir."""
import pathlib
import subprocess
import sys
import tempfile

cli = str(pathlib.Path(sys.argv[1]).resolve())


def run(*args, **kwargs):
    return subprocess.check_output(args, text=True, **kwargs).strip()


source = """sequent 1
extern foreign u32 v0 worker3_foreign f u32
extern other u32 seq_local_v1 worker3_foreign f u32
func local_v0 u32
join entry x:u32
cut add x 1 -> y:u32
return y
end
func calculate u32
join entry x:u32
cut call.foreign x -> a:u32
cut call.other a -> b:u32
cut call.local_v0 b -> c:u32
return c
end
func swap u32
join entry x:u32 y:u32
jump loop x y 1
join loop a:u32 b:u32 n:u32
cut eq n 0 -> done:bool
branch done exit a | step b a n
join step a:u32 b:u32 n:u32
cut sub n 1 -> n2:u32
jump loop a b n2
join exit value:u32
return value
end
func bits u32
join entry x:u32 n:u32
cut shl x n -> a:u32
cut shr x n -> b:u32
cut xor a b -> c:u32
return c
end
"""

with tempfile.TemporaryDirectory() as directory:
    root = pathlib.Path(directory)
    src = root / "test.seq"
    src.write_text(source)
    c = root / "out.c"
    py = root / "out.py"
    exe = root / "out"
    c.write_text(run(cli, "compile", "c", str(src)) + """
unsigned long v0(unsigned long x) { return x * 2UL; }
unsigned long seq_local_v1(unsigned long x) { return x * 2UL; }
int main(void) {
    if (seq_calculate(9UL) != 37UL) return 1;
    if (seq_swap(7UL, 19UL) != 19UL) return 2;
    if (seq_bits(4294967295UL, 33UL) != 2147483649UL) return 3;
    return 0;
}
""")
    subprocess.check_call(["cc", "-std=c89", "-pedantic-errors", str(c), "-o", str(exe)])
    subprocess.check_call([str(exe)])
    (root / "worker3_foreign.py").write_text("def f(x): return x * 2\n")
    py.write_text(run(cli, "compile", "python", str(src)) + """
assert seq_calculate(9) == 37
assert seq_swap(7, 19) == 19
assert seq_bits(4294967295, 33) == 2147483649
""")
    subprocess.check_call([sys.executable, str(py)])
    assert run(cli, "run", str(src), "swap", "7", "19") == "19"
    assert run(cli, "run", str(src), "bits", "4294967295", "33") == "2147483649"

    for symbol, diagnostic in (
        ("return", "keyword"),
        ("seq_f", "collides with generated function"),
        ("__LINE__", "predefined macro"),
        ("__FILE__", "predefined macro"),
    ):
        src.write_text("sequent 1\nextern ext u32 " + symbol +
                       " worker3_foreign f u32\nfunc f u32\njoin entry\nreturn 0\nend\n")
        result = subprocess.run([cli, "compile", "c", str(src)], text=True, capture_output=True)
        assert result.returncode and "C external symbol" in result.stderr, result.stderr
        assert diagnostic in result.stderr, result.stderr
        run(cli, "compile", "python", str(src))

    src.write_text("""sequent 1
extern one u32 shared worker3_foreign f u32
extern two u32 shared worker3_foreign f u32 u32
func f u32
join entry
return 0
end
""")
    result = subprocess.run([cli, "compile", "c", str(src)], text=True, capture_output=True)
    assert result.returncode and "conflicting C external declarations" in result.stderr

print("worker3 C/Python backend regressions passed")
