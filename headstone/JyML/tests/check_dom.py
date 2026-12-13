"""Cumulative Stage 5 gate for located markup, type checking, and live DOM."""
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from browser import engine_names, run_browsers
from check_backend import BUILD, COMPILER, compile_in, compile_program


FIXTURES = Path(__file__).resolve().parent / 'dom'


def walk(node):
    yield node
    for child in node.get('children', []):
        yield from walk(child)


def check_ast(directory):
    encoded = compile_in(directory, '--emit-ast', 'program.jyml')
    assert encoded == compile_in(directory, '--emit-ast', 'program.jyml')
    nodes = list(walk(json.loads(encoded)))
    kinds = {node['kind'] for node in nodes}
    expected = {'html', 'dom', 'markup_element', 'markup_attr', 'markup_spread',
                'markup_text', 'markup_comment', 'hole'}
    assert expected <= kinds, expected - kinds
    source = (directory / 'program.jyml').read_bytes()
    comment = next(node for node in nodes if node.get('text') == 'preserved ${as text}')
    start, end = comment['span'][:2]
    assert source[start:end] == b'<!--preserved ${as text}-->', comment


def check_diagnostics(directory):
    path = directory / 'invalid.jyml'
    output = directory / 'existing.mjs'
    output.write_bytes(b'prior output\n')
    for body, site, message in (
        ('<p><em>text</p>', '</p>', r'mismatch|expected .*em|closing'),
        ('<p><div>text</div></p>', '<div>', r'nest|child|inside'),
        ('<p>${html {<div>text</div>}}</p>', '${html {<div>text</div>}}', r'nest|child|inside'),
        ('<div><script src="/test.js"></script></div>', '<script', r'script|element|tag'),
        ('<button onclick="${"oops"}">x</button>', 'onclick', r'attribute|event'),
        ('<a href="jav&#x61;script:alert(1)">bad</a>', 'href="jav&#x61;script:alert(1)"',
         r'url|scheme|href'),
        ('<p>&unknownentity;</p>', '&unknownentity;', r'entity'),
        ('<p>${false}</p>', '${false}', r'child|render|type'),
        ('<p>${[true; false]}</p>', '${[true; false]}', r'child|render|type'),
        ('<input disabled="${"no"}">', 'disabled="${"no"}"', r'bool|type|attribute'),
        ('<p ...${{onclick = "bad"}}>x</p>', '...${{onclick = "bad"}}', r'attribute|event|spread'),
    ):
        line = f'  {body}'
        path.write_text(f'let bad = html {{\n{line}\n}};;\n', encoding='utf-8')
        result = subprocess.run([COMPILER, path.name, '-o', output.name], cwd=directory,
                                capture_output=True, timeout=30)
        diagnostic = result.stderr.decode()
        assert result.returncode == 1 and not result.stdout, (body, result)
        match = re.match(r'^invalid\.jyml:2:(\d+): (.*)', diagnostic)
        assert match and re.search(message, match[2], re.IGNORECASE), (body, diagnostic)
        first_column = line.index(site) + 1
        assert first_column <= int(match[1]) <= first_column + len(site), (body, diagnostic)
        assert output.read_bytes() == b'prior output\n'


def main():
    with tempfile.TemporaryDirectory(dir=BUILD, prefix='dom-') as tmp:
        directory = Path(tmp) / 'served'
        shutil.copytree(FIXTURES, directory)
        check_ast(directory)
        check_diagnostics(directory)
        compile_program(directory, 'plain')
        compile_program(directory, 'optimized', '-O2')
        (directory / 'program.jyml').unlink()
        subprocess.run(['node', '--input-type=module', '-e', '''
            const program = await import("./plain.mjs");
            if (program.effect_order(undefined) !== 1234n) throw Error("wrong description effects");
            if (!Object.isFrozen(program.description) || !Object.isFrozen(program.template)) {
                throw Error("descriptions must be immutable");
            }
        '''], cwd=directory, check=True, timeout=30)
        run_browsers(directory, '''
            const {verify} = await import("./verify.mjs");
            verify(await import("./plain.mjs"));
            verify(await import("./optimized.mjs"));
        ''')
    print(f'JyML stage 5 DOM tests passed (Node and {engine_names()})')


if __name__ == '__main__':
    main()
