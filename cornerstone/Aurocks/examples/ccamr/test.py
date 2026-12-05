#!/usr/bin/env python3
"""Exercise a CCAMR-authored grammar and companion with the native Aurocks tool."""

import pathlib
import subprocess
import sys
import tempfile


def run(*args, **kwargs):
    return subprocess.run(args, capture_output=True, text=True, **kwargs)


example = pathlib.Path(__file__).resolve().parent
library = example.parent.parent / "lua" / "laurocks.lua"
host, aurocks, cc = sys.argv[1:]
with tempfile.TemporaryDirectory(prefix="laurocks-") as directory:
    output = pathlib.Path(directory)
    result = run(host, library, example / "commands.lua", output)
    assert result.returncode == 0, result.stderr
    assert {path.name for path in output.iterdir()} == {"commands.g", "foobar.i"}
    grammar = output / "commands.g"
    parser = output / "commands.c"
    executable = output / "commands"
    for backend in ("portable", "liblr"):
        result = run(aurocks, "--backend", backend, grammar, "-o", parser)
        assert result.returncode == 0, result.stderr
        result = run(cc, "-std=c99", "-Wall", "-Wextra", "-Werror",
                     "-I", output, example / "main.c", parser, "-o", executable)
        assert result.returncode == 0, result.stderr
        for value in ("quit", "restart"):
            result = run(executable, f" {value};")
            assert (result.returncode, result.stdout, result.stderr) == (0, value + "\n", "")
        for value, expected in (
            ("quit,", "use ';' instead of ','"),
            ("quit", "incomplete command; expected a name followed by ';'"),
            ("other;", "expected 'quit;' or 'restart;'"),
        ):
            result = run(executable, value)
            assert (result.returncode, result.stdout, result.stderr) == (1, "", expected + "\n")

    profile = output / "invalid.lua"
    profile.write_text('{!sink:"pending.i"}\n{!sink#grammar:"../outside.g"}\n'
                       'return {code = "code", grammar = "grammar"}\n')
    result = run(host, library, profile, output)
    assert result.returncode != 0 and "quoted output basename" in result.stderr, result.stderr
    assert not (output / "pending.i").exists()

    profile.write_text('{!sink:"pending.i"}\n{!sink#other:"pending.i"}\n'
                       'return {code = "code", other = "other"}\n')
    result = run(host, library, profile, output)
    assert result.returncode != 0 and "duplicate sink path" in result.stderr, result.stderr
    assert not (output / "pending.i").exists()

    profile.write_text(r'''
{!sink#grammar:"quoted.g"}
{!sink:"quoted.i"}
local l = ...
return {
    grammar = l.grammar {
        start = "entry",
        rules = {
            {lhs = "entry", rhs = {l.literal('a"\\?')}, action = "$$ = NULL;"},
            {lhs = "entry", rhs = {}},
        },
    },
    code = l.diagnostics {
        name = "quoted_diagnostic", entrypoint = "parse_quoted", fallback = '??/"\\',
    },
}
''')
    result = run(host, library, profile, output)
    assert result.returncode == 0, result.stderr
    result = run(aurocks, "--entrypoint", "parse_quoted", output / "quoted.g", "-o", parser)
    assert result.returncode == 0, result.stderr
    driver = output / "quoted_driver.c"
    driver.write_text(r'''
#include "quoted.i"
void *parse_quoted(const char *);
int main(void) {
    (void)parse_quoted("bad");
    const char *error = quoted_diagnostic();
    if (!error || strcmp(error, "?" "?/\"\\")) return 1;
    if (parse_quoted("a\"\\?") || quoted_diagnostic()) return 2;
    if (parse_quoted("") || quoted_diagnostic()) return 3;
    return 0;
}
''')
    result = run(cc, "-std=c99", "-Wall", "-Wextra", "-Werror",
                 driver, parser, "-o", executable)
    assert result.returncode == 0, result.stderr
    result = run(executable)
    assert result.returncode == 0, result
