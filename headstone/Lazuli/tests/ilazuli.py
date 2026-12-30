#!/usr/bin/env python3
"""Exercise the separately generated ilazuli CLI and Lazuli directives."""
import pathlib
import subprocess
import sys
import tempfile

binary = str(pathlib.Path(sys.argv[1]).resolve())


def run(*args, stdin="", status=0):
    p = subprocess.run([binary, *args], input=stdin, text=True, capture_output=True, timeout=30)
    assert p.returncode == status, (p.args, p.returncode, p.stdout, p.stderr)
    return p


assert run("--version").stdout.startswith("ilazuli (REPLGen SDK ")
assert run("--eval", "6 * 7").stdout == "42\n"
assert run("--check", "raise 'must not run'").stdout == ""
assert "SyntaxError" in run("--check", "def unfinished", status=1).stderr
assert "incomplete input" in run("--plain", stdin="def unfinished\n", status=1).stderr

session = run("--plain", "--no-history", stdin="""\
value = 84
value / 2
@value = 73
@value
@:inspect
@:check value = 0; raise "must not run"
@:ast value / 2
@:bytecode value / 2
@:source-directives # {!build#app:(fast, "dev")}
@:locals val
@:debug locals val
@:symbols prin
@:features jso
@:require json
@:require json
@:loaded
@:require /etc/unknown.rb
JSON.parse("42")
@:split
@:locals
@:loaded
@:require json
@:next
@:locals val
@:reset
@:locals
@:inspect
@:loaded
@:ruby-help
@:quit
""")
out = session.stdout.splitlines()
assert out[:6] == ["84", "42", "73", "73", "73", "Syntax OK"], session.stdout
assert any("Var" in line and '"value"' in line for line in out), session.stdout
assert any("Local" in line and "value" in line for line in out), session.stdout
assert any("Call" in line and " /" in line for line in out), session.stdout
assert '{!build#app:(fast, "dev")}' in out, session.stdout
assert out.count("value = 84") == 3, session.stdout
assert "print" in out and "json" in out, session.stdout
assert out.count("Loaded json") == 2 and "Already loaded: json" in out, session.stdout
assert out.count('["json.rb"]') == 1 and out.count("[]") == 2, session.stdout
assert out.count("No matching local variables") == 2, session.stdout
assert "Interpreter reset" in out and "nil" in out, session.stdout
assert any("Unknown built-in feature: /etc/unknown.rb" in line for line in out), session.stdout
assert "@:reset: replace this pane's VM with a fresh one" in out, session.stdout
assert not session.stderr, session.stderr

with tempfile.TemporaryDirectory() as directory:
    directive = pathlib.Path(directory) / "echo.rb"
    directive.write_text('repl_args + ":" + (defined_value = 42).to_s\n')
    p = run("--plain", "--no-history", "--directive", "ruby", "ruby-echo", str(directive),
            stdin="defined_value = 7\n@:ruby-echo hello; raise 'no'\ndefined_value\n@:quit\n")
    assert p.stdout.splitlines() == ["7", "\"hello; raise 'no':42\"", "7"], p.stdout

print("ilazuli: generated CLI, Ruby analysis directives, persistent panes, reset and script engine passed")
