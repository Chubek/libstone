"""Cumulative Stage 2 gate: inference, checking, AMIR replay and execution."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build'
SDK = ROOT.parents[1] / 'cornerstone/Amalgam8/SDK'
CLI = BUILD / 'jymlc'
CORE = '../tests/core.jyml'


def run(*args):
    return subprocess.run([CLI, *args], cwd=BUILD, capture_output=True)


def success(*args):
    result = run(*args)
    assert result.returncode == 0, (args, result.stderr.decode())
    assert not result.stderr, result.stderr
    return result.stdout


def check_execution():
    assert not success('--check', CORE)
    success(CORE, '-o', 'core.mjs')
    success('--emit-amir', CORE, '-o', 'core.amir.json')
    unit = json.loads((BUILD / 'core.amir.json').read_bytes())
    assert unit['source_semantics'] == 'functional-v1', unit
    assert {'Float', 'Char', 'Bytes'} <= set(unit['opaque_types']), unit
    env = dict(os.environ, PYTHONPATH=str(SDK))
    replayed = subprocess.check_output(
        [sys.executable, '-m', 'am8sdk', 'adapt', '-t', 'JavaScript', 'core.amir.json'],
        cwd=BUILD, env=env,
    )
    assert replayed == (BUILD / 'core.mjs').read_bytes()
    subprocess.run(['node', '--input-type=module', '-e', '''
        import * as core from "./core.mjs";
        const expected = {
            int_id: 42n, bool_id: true, local_id: 42n, partial: 42n, captured: 42n,
            shadowed: 42n, unicode_local: 42n, café: 42n, fixed_weak: 42n, higher: 42n,
            fact: 720n, counted: 42n, mutual: true, repeated_int: 42n,
            repeated_bool: true, truncated: -2n, discarded: 42n, simultaneous: 35n,
            and_skips: false, or_skips: true, if_skips: 42n, sequence: 42n,
            nothing: undefined, forced: 42n, radix: 42n, number: 42.5, rounded: 42n,
            character: "🙂", text: "café 🙂\\n",
        };
        for (const [name, value] of Object.entries(expected)) {
            if (!(name in core) || core[name] !== value) {
                throw Error(`wrong result for ${name}: ${core[name]}`);
            }
        }
        if (!(core.octets instanceof Uint8Array) || String(core.octets) !== "65,255,0") {
            throw Error("wrong bytes result");
        }
        if ("id" in core || "twice" in core || "repeat" in core
            || core.plus_seven(35n) !== 42n || core.id_export(42n) !== 42n) {
            throw Error("wrong export or closure");
        }
    '''], cwd=BUILD, check=True)


def check_inference():
    inferred = success('--infer', CORE).decode().splitlines()
    for signature in (
        "val id : 'a -> 'a", 'val int_id : int', 'val bool_id : bool',
        'val make_adder : int -> int -> int', 'val number : float',
        'val character : char', 'val octets : bytes', 'val nothing : unit',
        'val weak : int -> int', 'val force : unit -> int',
    ):
        assert signature in inferred, (signature, inferred)

    encoded = success('--emit-typed-ir', CORE)
    assert encoded == success('--emit-typed-ir', CORE)
    typed = json.loads(encoded)
    nodes = typed['tree']['children']
    identity = nodes[0]['children'][0]
    use = nodes[1]['children'][1]['children'][0]
    assert identity['quantified'], identity
    assert use['binding'] == identity['id'], (identity, use)
    assert str(use['type']) in typed['types'], use


def check_rejections():
    source = BUILD / 'invalid-core.jyml'
    output = BUILD / 'core.mjs'
    original = output.read_bytes()
    for text, diagnostic in (
        ('let infinity x = x x', r'occurs|infinite'),
        ('let x = missing', r'unbound|unknown.*name'),
        ('let x : bool = 1', r'type|unif|annotat'),
        ('let x = 1 2', r'type|unif|applic|function'),
        ('let x = if 0 then true else false', r'type|unif|condition'),
        ('let x = if true then 1 else false', r'type|unif|branch'),
        ('let () = 1', r'type|unif|unit'),
        ('let rec _ = fun x -> x', r'recursive.*name'),
        ('let attempt = let f = (fun x -> x) (fun x -> x) in '
         'let number = f 1 in f true', r'type|unif|restriction'),
    ):
        source.write_text(text, encoding='utf-8')
        result = run(source.name, '-o', output.name)
        err = result.stderr.decode()
        assert result.returncode == 1 and not result.stdout, (text, result)
        assert re.search(r'^invalid-core\.jyml:\d+:\d+: ', err), (text, err)
        assert re.search(diagnostic, err, re.IGNORECASE), (text, err)
        assert output.read_bytes() == original


if __name__ == '__main__':
    check_execution()
    check_inference()
    check_rejections()
    print('JyML stage 2 core tests passed')
