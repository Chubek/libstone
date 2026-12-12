"""Cumulative frontend gate; keep all generated artifacts under build/."""
import json
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build'
CLI = BUILD / 'jymlc'
TESTS = ROOT / 'tests'


def run(*args, cwd=ROOT):
    return subprocess.run([CLI, *args], cwd=cwd, capture_output=True)


def success(*args, cwd=ROOT):
    result = run(*args, cwd=cwd)
    assert result.returncode == 0, result.stderr.decode()
    assert not result.stderr, result.stderr
    return result.stdout


def failure(path, mode, location, message, output=None):
    args = [mode, path] if output is None else [mode, path, '-o', output]
    result = run(*args, cwd=BUILD)
    assert result.returncode == 1, (path, result)
    assert not result.stdout, result.stdout
    prefix = f'{path}:{location}: ' if location else f'{path}: '
    assert result.stderr.decode().startswith(prefix), result.stderr
    assert message in result.stderr.decode(), result.stderr


def rows(entries, depth=0):
    for entry in entries:
        fields = {key: value for key, value in entry.items() if key != 'children'}
        yield '  ' * depth + json.dumps(fields, ensure_ascii=False, separators=(',', ':'))
        yield from rows(entry.get('children', []), depth + 1)


def snapshot(mode, name):
    fixture = TESTS / 'frontend.jyml'
    emitted = success(mode, fixture)
    assert emitted == success(mode, '../tests/frontend.jyml', cwd=BUILD)
    data = json.loads(emitted)
    actual = '\n'.join(rows(data if isinstance(data, list) else [data])) + '\n'
    (BUILD / name).write_text(actual, encoding='utf-8')
    expected = (TESTS / name).read_text(encoding='utf-8')
    assert actual == expected, f'{name} differs; actual snapshot is in {BUILD / name}'


def check_token_spelling(path):
    source = path.read_bytes()
    tokens = json.loads(success('--emit-tokens', path))
    for token in tokens:
        start, end, *_ = token['span']
        assert 0 <= start <= end <= len(source), token
        assert source[start:end].decode() == token['text'], token
    return tokens


def main():
    snapshot('--emit-tokens', 'frontend.tokens')
    snapshot('--emit-ast', 'frontend.ast')

    fixture = TESTS / 'surface.jyml'
    tokens = check_token_spelling(fixture)
    assert sum(token['kind'] == 'HOLE_OPEN' for token in tokens) == 2
    tree = json.loads(success('--emit-ast', fixture))
    kinds = {json.loads(row)['kind'] for row in rows([tree])}
    expected = {
        'array', 'assign', 'bytes', 'char', 'constructor_pattern', 'css', 'deref',
        'dom', 'external', 'float', 'guard', 'hole', 'html', 'if', 'import',
        'lambda', 'let_in', 'let_rec', 'list', 'match', 'module', 'open',
        'program', 'project', 'qualified', 'record', 'record_type', 'sequence',
        'signature', 'string', 'structure', 'tuple', 'type_apply', 'type_arrow',
        'type_params', 'unary', 'unit', 'val', 'variant', 'wildcard', 'xpath',
    }
    assert expected <= kinds, expected - kinds

    bad = BUILD / 'invalid-frontend.jyml'
    output = BUILD / 'frontend-output.json'
    output.write_bytes(b'previous output\n')
    for source, mode, position, message in (
        (b'(* closed *)\nlet x = \xff', '--emit-tokens', '2:9', 'UTF-8'),
        (b'\xef\xbb\xbflet x = 1', '--emit-tokens', '1:1', 'BOM'),
        (b'\n(* outer (* nested *)', '--emit-tokens', '2:1', 'comment'),
        (b'let a = "bad\\q"', '--emit-tokens', '1:13', 'escape'),
        (b'let x = "\\u{d800}"', '--emit-tokens', '1:10', 'scalar'),
        ('let y = b"é"'.encode(), '--emit-tokens', '1:11', 'byte string'),
        (b'let a = 0xff_', '--emit-tokens', '1:13', 'separator'),
        ('let é = ☃ `'.encode(), '--emit-tokens', '1:11', 'unexpected'),
        (b'let x = html { ${ 1', '--emit-ast', '1:16', 'interpolation'),
        (b'let x =\n  (1 + )', '--emit-ast', '2:8', 'expression'),
        (b'let x = 1 < 2 < 3', '--emit-ast', '1:15', 'comparison'),
        (b'let x = fun a -> a', '--check', '1:9', 'bootstrap backend'),
        (b'let x = 1;;\nlet x = 2', '--check', '2:5', 'duplicate binding'),
        (b'let x = 1;;\nlet y = z', '--check', '2:5', 'unbound name'),
    ):
        bad.write_bytes(source)
        failure(bad.name, mode, position, message, output.name)
        assert output.read_bytes() == b'previous output\n'

    bad.write_bytes(b'let x = (')
    assert json.loads(success('--emit-tokens', bad))[-1]['span'][:2] == [9, 9]
    failure(bad.name, '--emit-ast', '1:10', 'expression')

    bad.write_bytes('(* λ *)\r\n'.encode())
    assert json.loads(success('--emit-ast', bad)) == {
        'kind': 'program', 'span': [0, len(bad.read_bytes()), 1, 1, 2, 1],
    }

    # Compile and execute the same bootstrap subset through UTF-8 source and
    # nested comments, and exercise relative paths outside the project directory.
    sample = BUILD / 'frontend-execution.jyml'
    sample.write_text('(* café (* nested *) *)\nlet calc = (0 - 7) / 3 + 6 * 2\n'
                      'let ready = true\n', encoding='utf-8')
    assert success('--check', sample.name, cwd=BUILD) == b''
    assert success(sample.name, '-o', 'frontend.mjs', cwd=BUILD) == b''
    subprocess.run(['node', '--input-type=module', '-e',
                    'import {calc, ready} from "./frontend.mjs";'
                    'if (calc !== 10n || ready !== true) throw Error("wrong result");'],
                   cwd=BUILD, check=True)
    assert success('--emit-ast', sample.name, '-o', output.name, cwd=BUILD) == b''
    assert json.loads(output.read_bytes())['kind'] == 'program'
    original = sample.read_bytes()
    failure(sample.name, '--emit-ast', None, 'refusing to overwrite source', sample.name)
    assert sample.read_bytes() == original
    print('JyML stage 1 frontend tests passed')


if __name__ == '__main__':
    main()
