"""Cumulative Stage 4 gate: portable ES modules, optimization, and debugging."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from browser import engine_names, run_browsers


ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build'
SDK = ROOT.parents[1] / 'cornerstone/Amalgam8/SDK'
COMPILER = BUILD / 'jymlc'
FIXTURES = ROOT / 'tests/backend'


def compile_in(directory, *args):
    result = subprocess.run([COMPILER, *args], cwd=directory, capture_output=True, timeout=30)
    assert result.returncode == 0 and not result.stderr, (args, result.stderr.decode())
    return result.stdout


def compile_program(directory, name, *options):
    source = 'program.jyml'
    output = directory / f'{name}.mjs'
    compile_in(directory, *options, source, '-o', output.name)
    js = output.read_bytes()
    assert js == compile_in(directory, *options, source)
    assert b'sourceMappingURL=data:application/json' in js
    assert not re.search(rb'^import .* from ["\']file:', js, re.MULTILINE)

    encoded = compile_in(directory, *options, '--emit-amir', source)
    assert encoded == compile_in(directory, *options, '--emit-amir', source)
    amir = directory / f'{name}.json'
    amir.write_bytes(encoded)
    replay = subprocess.check_output(
        [sys.executable, '-m', 'am8sdk', 'adapt', '-t', 'JavaScript', amir.name],
        cwd=directory, env=dict(os.environ, PYTHONPATH=str(SDK)), timeout=30,
    )
    assert replay == js
    return json.loads(encoded)


def check_inspection(directory):
    for mode in ('--emit-anf', '--emit-js-ast'):
        dump = compile_in(directory, mode, 'program.jyml')
        assert dump == compile_in(directory, mode, 'program.jyml')
        tree = json.loads(dump)
        if mode == '--emit-js-ast':
            assert tree['type'] == 'Program' and tree['sourceType'] == 'module'
            assert any(node['type'] == 'ImportDeclaration' for node in tree['body'])
        else:
            assert tree['source_semantics'] == 'functional-v1'
            assert b'"let*"' in dump

    (directory / 'nested').mkdir()
    compile_in(directory, 'program.jyml', '--emit-js-ast', '-o', 'nested/module.json')
    tree = json.loads((directory / 'nested/module.json').read_text(encoding='utf-8'))
    assert any(node['type'] == 'ImportDeclaration' and node['source']['value'] == '../host.mjs'
               for node in tree['body'])


def check_optimization(plain, optimized):
    def binding(unit, public):
        local = next(entry if isinstance(entry, str) else entry[0]
                     for entry in unit['exports']
                     if (entry if isinstance(entry, str) else entry[1]) == public)
        value = dict(unit['bindings'])[local]
        while value[0] == 'loc':
            value = value[2]
        return value

    assert binding(plain, 'folded') != ['int', '42']
    assert binding(optimized, 'folded') == ['int', '42']


def check_foreign_signatures(directory):
    invalid = directory / 'invalid.jyml'
    output = directory / 'plain.mjs'
    before = output.read_bytes()
    for first, second in (('int -> int', 'string -> string'),
                          ('int list -> int', 'string list -> int')):
        invalid.write_text(
            f'external one : {first} = "./host.mjs" "twice";;\n'
            f'external two : {second} = "././host.mjs" "twice";;\n',
            encoding='utf-8',
        )
        for options in (('--check',), ('-O2', '-o', output.name)):
            result = subprocess.run([COMPILER, *options, invalid.name], cwd=directory,
                                    capture_output=True, timeout=30)
            diagnostic = result.stderr.decode()
            assert result.returncode == 1 and not result.stdout, result
            assert re.search(r'invalid\.jyml:2:\d+: .*?(foreign|external).*?(type|signature)',
                             diagnostic, re.IGNORECASE), diagnostic
            assert output.read_bytes() == before


def check_node(directory):
    subprocess.run(['node', '--enable-source-maps', '--input-type=module', '-e', '''
        import {verify} from "./verify.mjs";
        const plain = verify(await import("./plain.mjs"));
        const optimized = verify(await import("./optimized.mjs"));
        for (const [index, error] of plain.entries()) {
            if (error.message !== optimized[index].message) throw Error("changed trap");
        }
        for (const error of [plain[0], optimized[0]]) {
            if (!/support\\.jyml:7:30\\b/.test(error.stack)) throw Error(error.stack);
        }
    '''], cwd=directory, check=True, timeout=45)


def check_browser(directory):
    run_browsers(directory, '''
        const {verify} = await import("./verify.mjs");
        const plain = verify(await import("./plain.mjs"));
        const optimized = verify(await import("./optimized.mjs"));
        if (plain.some((error, i) => error.message !== optimized[i].message)) {
            throw Error("changed trap");
        }
    ''')


def main():
    with tempfile.TemporaryDirectory(dir=BUILD, prefix='backend-') as tmp:
        directory = Path(tmp)
        source = directory / 'source'
        shutil.copytree(FIXTURES, source)
        plain = compile_program(source, 'plain')
        optimized = compile_program(source, 'optimized', '-O2')
        check_optimization(plain, optimized)
        check_inspection(source)
        check_foreign_signatures(source)

        # Execution must need neither the source tree nor the compiler's runtime.
        relocated = directory / 'relocated'
        relocated.mkdir()
        for name in ('plain.mjs', 'optimized.mjs', 'host.mjs', 'verify.mjs'):
            shutil.move(source / name, relocated / name)
        shutil.rmtree(source)
        check_node(relocated)
        check_browser(relocated)
    print(f'JyML stage 4 ECMAScript backend tests passed (Node and {engine_names()})')


if __name__ == '__main__':
    main()
