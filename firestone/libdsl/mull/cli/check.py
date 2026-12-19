"""Verify that the MuLL entry point uses graph rules and native selection."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


launcher = sys.argv[1]
libdsl = Path(__file__).resolve().parents[2]


def run(*args, expected=0, env=None):
    result = subprocess.run([launcher, *args], capture_output=True, text=True, env=env)
    if result.returncode != expected:
        raise AssertionError(f"{args}: expected exit {expected}, got {result.returncode}: {result.stderr}")
    return result.stdout if expected == 0 else result.stderr


snapshot = re.search(r'R"MULL_RW\((.*?)\)MULL_RW"', (libdsl / "LibDSL.hpp").read_text(),
                     re.DOTALL).group(1)
assert snapshot == (libdsl / "rwbank/mull.sexpr").read_text()

expression = 'return true and (nil or +42);'
raw = run("--emit=ast", "-e", expression)
reduced = run("--emit=graph", "-e", expression)
assert run("--emit=graph", "-O0", "-e", expression) == raw
assert '(number "42"' in reduced and "(binary" not in reduced and "(unary" not in reduced
assert "break outside loop" in run("--check", "-e", "if false { break; }", expected=1)

program = """
val Math <- G:LoadLib("math");
var input <- Math:Sqrt(16);
ref value <- input;
val adjust <- fn(n) { return n - 2; };
while value < 6 { value <- value + 1; }
return [adjust(value + 10) * 7 / 4, "a" + "b", [1] + [2], false and G:DieWith("unreachable")];
"""
expected = "[24.5, ab, [1, 2], false]\n"
assert run("-p", "-e", program) == expected

if len(sys.argv) > 2 and sys.argv[2] == "--native":
    for level in ("-O0", "-O1"):
        assert run("--backend=x86-64", level, "-p", "-e", program) == expected
    assembly = run("-S", "-e", program)
    assert all(f"{op} %xmm1, %xmm0" in assembly for op in ("addsd", "subsd", "mulsd", "divsd"))
    assert "division by zero" in run("--backend=x86-64", "-e", "return 1 / -0;", expected=1)

    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        bank = root / "rules"
        bank.mkdir()
        rule = bank / "fixture.sexpr"
        rule.write_text('(rewrite fixture (number "7" (names) ?site) (number "42" (names) ?site))\n')
        package = root / "fixture"
        package.mkdir()
        (package / "Package.mull").write_text("return {value: 7};")
        exe = root / "app"
        run("--emit=exe", "--rewrite-rules", str(bank), "-I", str(root),
            "-p", "-o", str(exe), "-e", 'return G:LoadLib("fixture"):value;')
        rule.unlink()
        assert subprocess.check_output([exe], text=True) == "42\n"

    # Removing a catalog tile must prevent emitting arithmetic for that operation.
    with tempfile.TemporaryDirectory() as root:
        catalog = (libdsl / "instr/amd64.isa").read_text()
        catalog, count = re.subn(r"(?ms)^op add \{\n.*?^}\n", "", catalog, count=1)
        assert count == 1
        (Path(root) / "amd64.isa").write_text(catalog)
        diagnostic = run("-S", "-e", "return 1 + 2;", expected=1,
                         env={**os.environ, "LIBDSL_ISA_DIR": root})
        assert "unknown operation: add" in diagnostic

# FS is a dedicated global shared with isolated package scopes. Test the same
# authoring source through both the interpreter and compiled Mu3AC entry point.
bindings = Path(__file__).with_name("firestone.mull")
example = libdsl / "mull/examples/Firestone.mull"
backends = ["interpreter"]
if "--native" in sys.argv:
    backends.append("x86-64")
for backend in backends:
    engine = "--backend=" + backend
    assert run(engine, "-p", bindings) == "[" + ", ".join(["true"] * 30) + "]\n"
    assert run(engine, "-p", example) == "[Int, 42]\n"
    with tempfile.TemporaryDirectory() as directory:
        package = Path(directory) / "layout"
        package.mkdir()
        (package / "Package.mull").write_text("return {bytes: FS:Memory:Align(13, 8)};")
        assert run(engine, "-I", directory, "-p", "-e",
                   'return G:LoadLib("layout"):bytes;') == "16\n"
    assert "FS:Memory:Align:" in run(engine, "-e", "return FS:Memory:Align(1,3);", expected=1)

for source, diagnostic in [
    ('return G:Native("firestone");', "unregistered native library"),
    ("return G:Memory:Align(1,2);", "unknown member"),
    ("FS <- {};", "immutable binding"),
    ("return FS:Memory:Align(1.5,2);", "safe integer"),
    ("return FS:Memory:Align(9007199254740992,2);", "safe integer"),
    ("return FS:VM:Run([]);", "FS:VM:Run:"),
    ('return FS:VM:Run(FS:Front:Add(FS:Front:Int("9223372036854775807"),FS:Front:Int(1)));',
     "checked integer operation failed"),
    ('return FS:Rewrite:Apply("x", "?a", "?b");', "unbound rule variable"),
]:
    assert diagnostic in run("-e", source, expected=1)
assert run("--no-stdlib", "-p", "-e", "return FS:BigNum:GCD(12,9);") == "3\n"
assert "reserved" in run("--extern", "FS=cos:1", "-e", "return 1;", expected=2)
