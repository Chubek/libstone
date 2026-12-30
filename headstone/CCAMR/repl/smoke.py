"""Exercise the generated iccamr application's normal noninteractive entry points."""

import pathlib
import subprocess
import sys
import tempfile


def run(*args, source=None, status=0):
    result = subprocess.run(
        [sys.argv[1], "--no-history", *args],
        input=source,
        text=True,
        capture_output=True,
        timeout=8,
    )
    assert result.returncode == status, result
    return result


def main():
    assert "iccamr" in run("--version").stdout
    assert run("--eval", "21 * 2").stdout == "42\n"
    assert run("--eval", "return 7, nil, false").stdout == "7\tnil\tfalse\n"
    assert run("--check", "local x: Int64 = 1").stdout == ""
    assert run("--check", "if true then", status=1).stderr
    assert run("--eval", "while true do end", status=1).stderr

    with tempfile.TemporaryDirectory() as directory:
        script = pathlib.Path(directory, "fixture.lua")
        script.write_text('seen = seen + 1\nprint("loaded", seen)\nreturn seen\n')
        directive = pathlib.Path(directory, "directive.lua")
        directive.write_text('return tostring(seen) .. "|" .. repl_args\n')
        failure = pathlib.Path(directory, "failure.lua")
        failure.write_text('error("file failure")\n')
        result = run(
            "--plain", "--directive", "ccamr", "echo", str(directive),
            source=f"""\
seen = 40
function increment()
  seen = seen + 1
  return seen
end
return increment()
@echo spaced "argument"
@load {script}
@inspect
@load {failure}
@debug last-error
@inspect
@globals seen
@split
return seen
@next
return seen
@tab another
return seen
@tab 1
return seen
@reset
return seen
@quit
""",
        )
        lines = result.stdout.splitlines()
        assert lines[5].startswith("Error: ") and lines[5].endswith("file failure"), result.stdout
        assert lines[6] == lines[5].removeprefix("Error: "), result.stdout
        assert lines[:5] + lines[7:] == [
            "41",
            'nil|spaced "argument"',
            "loaded\t42",
            "42",
            "[1] number: 42",
            "[1] number: 42",
            "seen : number",
            "nil",
            "42",
            "nil",
            "42",
            "CCAMR pane reset",
            "nil",
        ], result.stdout

    output = run(
        "--plain",
        source="""\
@tokens local value = 2
@ast return 1
@ir return 2
@typecheck local x: Int64 = 1
@typecheck local x: Int64 = "bad"
@backends
@debug last-error
@quit
""",
    ).stdout
    for text in ("1:7 name  value", "(return (integer 1))", "const 0 integer 2",
                 "Type check passed", "expected Int64, got String",
                 "Pane evaluator: reference_vm", "No VM failure recorded"):
        assert text in output, output


if __name__ == "__main__":
    main()
