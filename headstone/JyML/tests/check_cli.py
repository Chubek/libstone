#!/usr/bin/env python3
"""Verify CLI discovery and persistent REPL evaluation from another directory."""
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
COMPILER = ROOT / 'build/jymlc'


def cli(cwd, *args, **kwargs):
    return subprocess.run([COMPILER, *args], cwd=cwd, capture_output=True, text=True,
                          timeout=45, **kwargs)


with tempfile.TemporaryDirectory(prefix='jyml-cli-') as temporary:
    work = Path(temporary)
    help_result = cli(work, '--help')
    assert help_result.returncode == 0 and not help_result.stderr
    for option in ('--version', '--repl', '--check', '--emit-amir', '--emit-tokens', '--emit-ast',
                   '--infer', '--emit-typed-ir', '--emit-anf', '--emit-js-ast', '--html', '-o', '-O2'):
        assert option in help_result.stdout, option
    version = cli(work, '--version')
    assert version.returncode == 0 and version.stdout == 'jymlc 1.0.0\n'
    assert cli(work).returncode == 2
    assert cli(work, '--repl', '-o', 'out.mjs').returncode == 2

    (work / 'state.jyml').write_text('''\
external mark : int -> int = "./host.mjs" "mark";;
let counter = ref (mark 10);;
''', encoding='utf-8')
    (work / 'host.mjs').write_text('''\
export const mark = value => { console.log(`host called with ${value}`); return value; };
''', encoding='utf-8')
    package = work / 'node_modules/jyml-repl-check'
    package.mkdir(parents=True)
    (package / 'package.json').write_text('{"exports": {"import": "./entry.mjs"}}', encoding='utf-8')
    (package / 'entry.mjs').write_text('export const answer = 42n;\n', encoding='utf-8')
    positive = cli(work, '--repl', input='''\
(* ;; at the end of a comment line is not a terminator ;;
*)
import "state.jyml" as State;; (* trailing comment *)
let () = State.counter := !State.counter + 1;;
let read () = !State.counter;;
let counter = ref 99;;
let (one, two) = (1, 2);;
let id x = x;;
id true;; (* trailing comment splits these submissions *)
id (one + two);;
read ();;
counter := !counter + 1;;
!counter;;
let _ = html {<p>Text line ;;
still in HTML</p>};;
external package_answer : int = "jyml-repl-check" "answer";;
let x = package_answer in x;;
''')
    assert positive.returncode == 0, positive.stderr
    assert positive.stderr == ''
    lines = positive.stdout.splitlines()
    assert lines.count('host called with 10') == 1, lines
    assert "val id : 'a -> 'a" in lines, lines
    assert 'val one : int' in lines and 'val two : int' in lines, lines
    assert [line for line in lines if line.startswith('- :')] == [
        '- : bool = true', '- : int = 3', '- : int = 11', '- : unit = ()',
        '- : int = 100', '- : int = 42',
    ], lines

    recovery = cli(work, '--repl', input='''\
let counter = ref 1;;
let capture () = !counter;;
let counter = ref 2;;
let weak = ref [];;
let bad = weak := [true]; true + 1;; (* reject without refining weak *)
weak := [42];;
let failed = (counter := 3; 1 / 0);;
failed;;
capture ();;
!counter;;
''')
    assert recovery.returncode == 1, recovery
    assert 'operator operand type mismatch' in recovery.stderr, recovery.stderr
    assert 'Division by zero' in recovery.stderr, recovery.stderr
    assert 'unbound name failed' in recovery.stderr, recovery.stderr
    assert not any(line.startswith(('val bad', 'val failed')) for line in recovery.stdout.splitlines())
    assert recovery.stdout.splitlines()[-3:] == ['- : unit = ()', '- : int = 1', '- : int = 3']

print('JyML CLI and REPL checks passed')
