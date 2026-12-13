"""Cumulative Stage 6 gate: located query grammars, types, and native parity."""
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from browser import engine_names, run_browsers
from check_backend import BUILD, COMPILER, compile_in, compile_program
from check_dom import walk


FIXTURES = Path(__file__).resolve().parent / 'query'


def check_ast(directory):
    encoded = compile_in(directory, '--emit-ast', 'program.jyml')
    assert encoded == compile_in(directory, '--emit-ast', 'program.jyml')
    nodes = list(walk(json.loads(encoded)))
    source = (directory / 'program.jyml').read_bytes()
    for kind in ('css', 'xpath'):
        literals = [node for node in nodes if node['kind'] == kind]
        assert len(literals) >= 8, (kind, len(literals))
        for node in literals:
            start, end = node['span'][:2]
            assert source[start:end].decode() == f"{kind} {{{node['text']}}}", node
            children = list(walk(node))[1:]
            assert children and any(child['kind'].startswith(kind + '_') for child in children)
            for child in children:
                child_start, child_end = child['span'][:2]
                assert start <= child_start <= child_end <= end, child

    typed = json.loads(compile_in(directory, '--emit-typed-ir', 'program.jyml'))
    query_types = {'css': 'Selector', 'xpath': 'XPath'}
    for node in walk(typed['tree']):
        if node['kind'] in query_types:
            assert typed['types'][str(node['type'])]['kind'] == query_types[node['kind']], node

    signatures = set(compile_in(directory, '--infer', 'program.jyml').decode().splitlines())
    expected = {
        'val typed_span : tag_span Selector',
        'val css_first : DOM -> tag_span Handle option',
        'val css_groups : DOM -> tag_any Handle list',
        'val css_upper : DOM -> tag_any Handle list',
        'val xp_nodes : DOM -> DOM list',
        'val xp_attributes : DOM -> Attribute list',
        'val xp_count_expr : float XPath',
        'val xp_string : DOM -> string',
        'val xp_bool : DOM -> bool',
    }
    assert expected <= signatures, expected - signatures


def check_diagnostics(directory):
    path = directory / 'invalid.jyml'
    output = directory / 'existing.mjs'
    output.write_bytes(b'prior output\n')
    for binding, expression, line, message in (
        ('bad', 'css { span, }', 2, r'css|selector'),
        ('bad', 'css { span > > em }', 2, r'css|selector|combinator'),
        ('bad', 'css { [data-code="x" i }', 2, r'css|attribute|bracket'),
        ('bad', 'css { span::before }', 2, r'css|pseudo'),
        ('bad', 'css { span:unknown() }', 2, r'css|pseudo'),
        ('bad', 'css { ${"span"} }', 2, r'interpolation'),
        ('bad', 'xpath { .//span[1 }', 2, r'xpath|predicate|bracket'),
        ('bad', 'xpath { child::span/ }', 2, r'xpath|step|path'),
        ('bad', 'xpath { count() }', 2, r'xpath|arity|arguments'),
        ('bad', 'xpath { count(2) }', 2, r'xpath|node.set|arguments|type'),
        ('bad', 'xpath { .//span | 2 }', 2, r'xpath|union|node.set'),
        ('bad', 'xpath { unknown-function(.) }', 2, r'xpath|function'),
        ('bad', 'xpath { .//${"span"} }', 2, r'interpolation'),
        ('bad : tag_p Selector', 'css { span }', None, r'type|unif|mismatch|annotation'),
        ('bad : tag_span Selector', 'css { span, em }', None, r'type|unif|mismatch|annotation'),
        ('bad : string XPath', 'xpath { count(.//span) }', None, r'type|unif|mismatch|annotation'),
        ('bad : (DOM list) XPath', 'xpath { .//span/@data-code }', None, r'type|unif|mismatch|annotation'),
    ):
        path.write_text(f'let {binding} =\n  {expression};;\n', encoding='utf-8')
        result = subprocess.run([COMPILER, path.name, '-o', output.name], cwd=directory,
                                capture_output=True, timeout=30)
        diagnostic = result.stderr.decode()
        assert result.returncode == 1 and not result.stdout, (binding, expression, result)
        located = re.match(r'^invalid\.jyml:(\d+):(\d+): (.*)', diagnostic)
        assert located and re.search(message, located[3], re.IGNORECASE), (expression, diagnostic)
        if line:
            assert int(located[1]) == line and 3 <= int(located[2]) <= len(expression) + 3, (
                expression, diagnostic)
        assert output.read_bytes() == b'prior output\n'


def main():
    with tempfile.TemporaryDirectory(dir=BUILD, prefix='queries-') as tmp:
        directory = Path(tmp) / 'served'
        shutil.copytree(FIXTURES, directory)
        check_ast(directory)
        check_diagnostics(directory)
        compile_program(directory, 'plain')
        compile_program(directory, 'optimized', '-O2')
        (directory / 'program.jyml').unlink()
        run_browsers(directory, '''
            const {verify} = await import("./verify.mjs");
            verify(await import("./plain.mjs"));
            verify(await import("./optimized.mjs"));
        ''')
    print(f'JyML stage 6 query tests passed ({engine_names()} differential checks)')


if __name__ == '__main__':
    main()
