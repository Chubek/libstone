"""Cumulative Stage 3 gate: data, effects, exhaustiveness, and modules."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build'
SDK = ROOT.parents[1] / 'cornerstone/Amalgam8/SDK'
COMPILER = BUILD / 'jymlc'
FIXTURE = '../tests/data/program.jyml'


def run(*args):
    return subprocess.run([COMPILER, *args], cwd=BUILD, capture_output=True)


def ok(*args):
    result = run(*args)
    assert result.returncode == 0, (args, result.stderr.decode())
    assert not result.stderr, result.stderr
    return result.stdout


def reject(path, diagnostic, located=None):
    output = BUILD / 'data.mjs'
    original = output.read_bytes()
    result = run(path, '-o', output.name)
    stderr = result.stderr.decode()
    assert result.returncode == 1 and not result.stdout, (path, result)
    assert re.search(rf'{re.escape(located or path)}:\d+:\d+: ', stderr), (path, stderr)
    assert re.search(diagnostic, stderr, re.IGNORECASE), (path, stderr)
    assert output.read_bytes() == original


def execute():
    assert not ok('--check', FIXTURE)
    ok(FIXTURE, '-o', 'data.mjs')
    encoded = ok('--emit-amir', FIXTURE)
    assert encoded == ok('--emit-amir', FIXTURE)
    unit = json.loads(encoded)
    assert unit['source_semantics'] == 'functional-v1', unit
    assert 'Data' in unit['opaque_types'], unit
    (BUILD / 'data.amir.json').write_bytes(encoded)
    replay = subprocess.check_output(
        [sys.executable, '-m', 'am8sdk', 'adapt', '-t', 'JavaScript', 'data.amir.json'],
        cwd=BUILD, env=dict(os.environ, PYTHONPATH=str(SDK)),
    )
    assert replay == (BUILD / 'data.mjs').read_bytes()
    subprocess.run(['node', '--input-type=module', '-e', '''
        import * as data from "./data.mjs";
        const expected = {
            total: 42n, mapped_total: 45n, folded: 42n, projected: 42n,
            projected_open: 42n, number: 42n,
            label: "café", scalar: "é", label_length: 4n, stored: 42n,
            guarded: 42n, guard_evaluations: 2n, matrix: 42n, alternative: 42n,
            vector_pattern: 42n, after_guard: 42n, arguments: 5n,
            argument_order: 123n, abstract_value: 42n, foreign: 42n,
        };
        for (const [name, value] of Object.entries(expected)) {
            if (data[name] !== value) throw Error(`${name}: ${data[name]}, expected ${value}`);
        }
        for (const name of ["bump", "counter", "hidden", "base"]) {
            if (name in data) throw Error(`private declaration exported: ${name}`);
        }
    '''], cwd=BUILD, check=True)
    ir = json.loads(ok('--emit-typed-ir', FIXTURE))
    assert any(node.get('sourcePath', '').endswith('/tree.jyml') for node in ir['tree']['children'])
    assert b'val folded : int' in ok('--infer', FIXTURE)


def check_diagnostics():
    bad = BUILD / 'invalid-data.jyml'
    for source, diagnostic in (
        ('let f = ref (fun x -> x);; let _ = f := (fun n -> n + 1);;'
         'let bad = (!f) true', r'type|unif|application'),
        ('let a = [|fun x -> x|];; let () = Array.set a 0 (fun n -> n + 1);;'
         'let bad = (Array.get a 0) true', r'type|unif|application'),
        ('type t = Same | Same', r'duplicate constructor'),
        ('let x = {present = 42};; let wrong = x.absent', r'field'),
        ('let f x = match x with | Some a -> a', r'missing|incomplete|exhaustive'),
        ('let f x = match x with | _ -> 1 | true -> 2', r'redundan|unreachable'),
        ('let f x = match x with | Some a when true -> a | None -> 0',
         r'missing|incomplete|exhaustive'),
        ('module M : sig val answer : int end = struct let answer = 42;; let hidden = 1 end;;'
         ' let x = M.hidden', r'hidden'),
        ('module M : sig val id : \'a -> \'a end = struct let id n = n + 1 end',
         r'polymorphic|signature'),
    ):
        bad.write_text(source, encoding='utf-8')
        reject(bad.name, diagnostic)

    cycle_a = BUILD / 'data-cycle-a.jyml'
    cycle_b = BUILD / 'data-cycle-b.jyml'
    cycle_a.write_text('import "./data-cycle-b.jyml" as B\n', encoding='utf-8')
    cycle_b.write_text('import "./data-cycle-a.jyml" as A\n', encoding='utf-8')
    reject(cycle_a.name, r'cyclic import', cycle_b.name)

    leaf = BUILD / 'dependency.jyml'
    parent = BUILD / 'using-dependency.jyml'
    leaf.write_text('let number = 42\n', encoding='utf-8')
    parent.write_text('import "./dependency.jyml";; let x = Dependency.number\n', encoding='utf-8')
    before = leaf.read_bytes()
    result = run(parent.name, '--emit-typed-ir', '-o', leaf.name)
    assert result.returncode == 1 and b'refusing to overwrite source' in result.stderr, result
    assert leaf.read_bytes() == before


def wide_literals():
    source = BUILD / 'wide-data.jyml'
    entries = '; '.join(str(i) for i in range(600))
    source.write_text(f'let vector = [|{entries}|];;\nlet list = [{entries}];;\n'
                      'let length = List.length list + Array.length vector;;\n'
                      'let end_value = Array.get vector 599;;\n', encoding='utf-8')
    ok(source.name, '-o', 'wide-data.mjs')
    subprocess.run(['node', '--input-type=module', '-e', '''
        import {length, end_value} from "./wide-data.mjs";
        if (length !== 1200n || end_value !== 599n) throw Error("wrong wide literal result");
    '''], cwd=BUILD, check=True)


if __name__ == '__main__':
    execute()
    check_diagnostics()
    wide_literals()
    print('JyML stage 3 data, effects, and modules tests passed')
