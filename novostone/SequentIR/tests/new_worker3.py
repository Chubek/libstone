"""Differential backend tests: python3 tests/new_worker3.py /path/to/seqir."""
import ctypes
import pathlib
import random
import subprocess
import sys
import tempfile

cli = str(pathlib.Path(sys.argv[1]).resolve())


def command(*args):
    return subprocess.check_output([cli, *map(str, args)], text=True).strip()


ops = ("add", "sub", "mul", "and", "or", "xor", "shl", "shr",
       "eq", "ne", "lt", "le", "gt", "ge")
comparisons = set(ops[8:])
program = "sequent 1\n"
for op in ops:
    program += (f"func op_{op} {'bool' if op in comparisons else 'u32'}\n"
                f"join entry x:u32 y:u32\ncut {op} x y -> r:"
                f"{'bool' if op in comparisons else 'u32'}\nreturn r\nend\n")
program += """func loop u32
join entry a:u32 b:u32 n:u32
jump again a b n
join again a:u32 b:u32 n:u32
cut eq n 0 -> done:bool
branch done exit a | step b a n
join step a:u32 b:u32 n:u32
cut sub n 1 -> next:u32
jump again a b next
join exit value:u32
return value
end
func calls u32
join entry x:u32 y:u32
cut call.op_mul x y -> a:u32
cut call.op_add a y -> b:u32
cut acquire b -> token:lin:u32
cut release token -> result:u32
return result
end
func bool_copy bool
join entry x:bool
cut copy x -> y:bool
return y
end
"""

with tempfile.TemporaryDirectory() as directory:
    root = pathlib.Path(directory)
    src = root / "input.seq"
    src.write_text(program)
    c_file = root / "out.c"
    c_file.write_text(command("compile", "c", src))
    library = root / "out.so"
    subprocess.check_call(["cc", "-std=c89", "-pedantic-errors", "-shared",
                           "-fPIC", str(c_file), "-o", str(library)])
    c = ctypes.CDLL(str(library))
    python = {}
    exec(compile(command("compile", "python", src), "<generated>", "exec"), python)

    def check(name, args):
        expected = int(command("run", src, name, *args))
        f = getattr(c, "seq_" + name)
        f.argtypes = [ctypes.c_ulong] * len(args)
        f.restype = ctypes.c_ulong
        actual_c = f(*args)
        actual_python = python["seq_" + name](*args)
        assert (actual_c, actual_python) == (expected, expected), (
            name, args, expected, actual_c, actual_python)

    rng = random.Random(323)
    pairs = [(0, 0), (0xffffffff, 1), (0xffffffff, 31),
             (0x80000000, 32), (0xffffffff, 33), (123, 0xffffffff)]
    pairs += [(rng.getrandbits(32), rng.getrandbits(32)) for _ in range(12)]
    for op in ops:
        for pair in pairs:
            check("op_" + op, pair)
    for n in range(8):
        check("loop", (7, 19, n))
    for pair in pairs:
        check("calls", pair)
    for value in (0, 1):
        check("bool_copy", (value,))

    for symbol in ("__STDC_HOSTED__", "__STDC_VERSION__",
                   "__STDC_UTF_16__", "__STDC_UTF_32__"):
        src.write_text(f"sequent 1\nextern ext u32 {symbol} math floor u32\n"
                       "func f u32\njoin entry\nreturn 0\nend\n")
        result = subprocess.run([cli, "compile", "c", str(src)], text=True,
                                capture_output=True)
        assert result.returncode and "predefined macro" in result.stderr, result.stderr
        command("compile", "python", src)

print("worker3 differential backend tests passed")
