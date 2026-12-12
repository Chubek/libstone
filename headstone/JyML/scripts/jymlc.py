"""CLI and SDK transport for the generated JyML frontend."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parents[1] / "cornerstone/Amalgam8/SDK"))
import am8sdk


class SourceError(ValueError):
    """A diagnostic beginning with a line and column."""


def frontend(source, tokens):
    command = [ROOT / 'build/parser']
    if tokens:
        command.append('--tokens')
    parsed = subprocess.run(command, input=source, capture_output=True)
    if parsed.returncode:
        if parsed.returncode == 1 and parsed.stderr:
            raise SourceError(parsed.stderr.decode().strip())
        raise ValueError("frontend process failed")
    return json.loads(parsed.stdout)


def located(node, message):
    _, _, line, column, _, _ = node['span']
    return SourceError(f'{line}:{column}: {message}')


def unsupported(node):
    form = node['text'] if node['kind'] in ('binary', 'unary') else node['kind']
    return located(node, f'{form!r} is not supported by the bootstrap backend')


def bootstrap_name(node):
    name = node['text']
    if not name.isascii() or not all(c.isalnum() or c == '_' for c in name):
        raise located(node, 'the bootstrap backend requires ASCII names without apostrophes')
    return name


def lower_expression(node):
    kind = node['kind']
    if kind == 'name':
        return ['var', bootstrap_name(node)]
    if kind == 'bool':
        return ['bool', node['text'] == 'true']
    if kind == 'int':
        value = node['text']
        if not value.isascii() or not value.isdecimal() or value != (value.lstrip('0') or '0'):
            raise located(node, 'the bootstrap backend requires canonical decimal integers')
        return ['int', value]
    if kind == 'group':
        return lower_expression(node['children'][0])
    if kind == 'binary' and node['text'] in ('+', '-', '*', '/'):
        left, right = node['children']
        return ['binary', node['text'], lower_expression(left), lower_expression(right)]
    raise unsupported(node)


def lower(ast):
    bindings, names = [], {}
    for declaration in ast.get('children', []):
        children = declaration.get('children', [])
        if declaration['kind'] != 'let' or len(children) != 2:
            raise unsupported(declaration)
        name, value = children
        if name['kind'] != 'name':
            raise unsupported(name)
        key = bootstrap_name(name)
        if key in names:
            raise located(name, f'duplicate binding {key}')
        names[key] = name
        bindings.append([key, lower_expression(value)])
    unit = dict(source_semantics='functional-v1', bindings=bindings, exports=list(names))
    target = am8sdk.load_target(am8sdk.default_targets_dir(), 'JavaScript')
    try:
        return unit, am8sdk.adapt(unit, target)
    except ValueError as exc:
        key, separator, message = str(exc).partition(': ')
        if separator and key in names:
            raise located(names[key], message) from exc
        raise


def publish(text, output, source):
    if not output:
        sys.stdout.buffer.write(text.encode('utf-8'))
        return
    if output.resolve() == source.resolve():
        raise ValueError("refusing to overwrite source")
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        out = Path(tmp) / 'output'
        out.write_text(text, encoding='utf-8')
        os.replace(out, output)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('source', type=Path)
    parser.add_argument('-o', type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--check', action='store_true')
    mode.add_argument('--emit-amir', action='store_true')
    mode.add_argument('--emit-tokens', action='store_true', help='emit located tokens as JSON')
    mode.add_argument('--emit-ast', action='store_true', help='emit the located source AST as JSON')
    args = parser.parse_args()
    try:
        tree = frontend(args.source.read_bytes(), args.emit_tokens)
        if args.emit_tokens or args.emit_ast:
            text = json.dumps(tree, indent=2, ensure_ascii=False) + '\n'
        else:
            unit, js = lower(tree)
            if args.check:
                return
            text = json.dumps(unit, indent=2) + '\n' if args.emit_amir else js
        publish(text, args.o, args.source)
    except SourceError as exc:
        parser.exit(1, f'{args.source}:{exc}\n')
    except (OSError, ValueError, RecursionError) as exc:
        parser.exit(1, f'{args.source}: {exc}\n')


if __name__ == '__main__':
    main()
