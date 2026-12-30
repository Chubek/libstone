#!/usr/bin/env python3
"""Run the generated executable, not an imitation of the REPL/CLI."""
import pathlib
import subprocess
import sys
import tempfile

binary = str(pathlib.Path(sys.argv[1]).resolve())
native = "--native" in sys.argv[2:]

def run(*args, stdin="", ok=True):
    result = subprocess.run([binary, *args], input=stdin, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
    assert (result.returncode == 0) == ok, (args, result.returncode, result.stdout, result.stderr)
    return result

assert "lazuli" in run("--version").stdout
assert {"matrix","json","erb","tempfile","logger","strscan"}.issubset(set(run("--features").stdout.splitlines()))
assert run("-e", "puts 6 * 7").stdout == "42\n"
assert run("-e", "x = 40", "-e", "puts x + 2").stdout == "42\n"
assert run("-c", "-e", "if true\n  puts 42\nend").stdout == "Syntax OK\n"
assert "SyntaxError" in run("-c", "-e", "if true", ok=False).stderr
assert "Assign" in run("--ast", "-e", "x = 1").stdout
assert run("--directives", "-e", '# {!build#app:(fast, "dev")}\nraise "no execution"').stdout == '{!build#app:(fast, "dev")}\n'
assert "SyntaxError" in run("-c", "-e", "# {!bad:(x,)}\n", ok=False).stderr
assert run("-e", "# {!unregistered}\nputs 42").stdout == "42\n"
assert run("--bytecode", "-e", "1 + 2").stdout.strip()
assert run(stdin="x = 40\nputs x + 2\n").stdout == "42\n"
assert run("-e", "puts ARGV[0]", "--", "test").stdout == "test\n"
repl = run("--plain", "--no-history", stdin="x = 40\nx + 2\n@value = 7\n@value\n@:quit\n")
assert "42" in repl.stdout and repl.stdout.count("7") >= 2, repl.stdout
with tempfile.TemporaryDirectory() as d:
    p = pathlib.Path(d)/"file.rb"
    p.write_text("puts 42\n")
    assert run(str(p)).stdout == "42\n"
    (p.parent/"sibling.rb").write_text("SIBLING = 42\n")
    loader = p.parent/"loader.rb"
    loader.write_text('p(require_relative("sibling"))\np(require_relative("sibling.rb"))\nputs SIBLING\n')
    assert run("--allow-filesystem", str(loader)).stdout == "true\nfalse\n42\n"
    ir = pathlib.Path(d)/"main.mlvm"
    run("--emit-mlvm", str(ir), "-e", "6 * 7")
    assert ir.stat().st_size>0
    run("--emit-mlvm",str(p),str(p),ok=False)
    assert p.read_text()=="puts 42\n"
    script = pathlib.Path(d)/"directive.rb"
    script.write_text("repl_args")
    result = run("--plain","--no-history","--directive","ruby","hello",str(script),
                 stdin="@:hello data\n@:quit\n")
    assert "data" in result.stdout, result.stdout
    if native:
        assert run("--native","-e","6 * 7").stdout=="42\n"
        assert run("--native","-e","nil").stdout=="nil\n"
        obj=pathlib.Path(d)/"ruby.o"
        run("--emit-native",str(obj),"-e","6 * 7")
        assert obj.read_bytes().startswith(b"\x7fELF")
    else:
        assert "not built" in run("--native","-e","6 * 7",ok=False).stderr
print("Generated Lazuli CLI, REPLGen directives and MLVM path passed")
