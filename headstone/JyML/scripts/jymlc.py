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


def frontend(source, mode):
    command = [ROOT / 'build/parser', mode]
    parsed = subprocess.run(command, input=source, capture_output=True)
    if parsed.returncode:
        if parsed.returncode == 1 and parsed.stderr:
            raise SourceError(parsed.stderr.decode().strip())
        raise ValueError("frontend process failed")
    return json.loads(parsed.stdout)


def format_type(types, root, quantified):
    variables = {}
    quantified = set(quantified)

    def render(key, parameter=False):
        ty = types[str(key)]
        if ty == 'var':
            if key not in variables:
                index = len(variables)
                name = chr(ord('a') + index % 26)
                if index >= 26:
                    name += str(index // 26)
                variables[key] = ("'" if key in quantified else "'_") + name
            return variables[key]
        if isinstance(ty, str):
            return ty
        text = f'{render(ty[0], True)} -> {render(ty[1])}'
        return f'({text})' if parameter else text

    return render(root)


def inference_report(typed):
    def report(declaration):
        children = declaration.get('children', [])
        if declaration['kind'] in ('let_group', 'let_rec'):
            for binding in children:
                yield from report(binding)
        elif children:
            name = children[0]
            while name['kind'] in ('annotated', 'group'):
                name = name['children'][0]
            if name['kind'] == 'name':
                ty = format_type(typed['types'], name['type'], name.get('quantified', []))
                yield f"val {name['text']} : {ty}\n"

    return ''.join(line for decl in typed['tree'].get('children', []) for line in report(decl))


def adapt(unit, aliases):
    if aliases:
        unit['exports'] = [[name, aliases[name]] if name in aliases else name
                           for name in unit['exports']]
    core = (ROOT / 'runtime/core.mjs').as_uri()
    for imported in unit.get('imports', []):
        if imported[1] == 'jyml:core':
            imported[1] = core
    target = am8sdk.load_target(am8sdk.default_targets_dir(), 'JavaScript')
    return am8sdk.adapt(unit, target)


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
    mode.add_argument('--infer', action='store_true', help='show inferred top-level binding types')
    mode.add_argument('--emit-typed-ir', action='store_true', help='emit resolved AST and types as JSON')
    args = parser.parse_args()
    try:
        source = args.source.read_bytes()
        if args.emit_tokens:
            data = frontend(source, '--tokens')
        elif args.emit_ast:
            data = frontend(source, '--ast')
        elif args.infer or args.emit_typed_ir:
            data = frontend(source, '--typed')
            if args.infer:
                publish(inference_report(data), args.o, args.source)
                return
        else:
            compiled = frontend(source, '--amir')
            data = compiled['unit']
            js = adapt(data, compiled['aliases'])
            if args.check:
                return
            if not args.emit_amir:
                publish(js, args.o, args.source)
                return
        publish(json.dumps(data, indent=2, ensure_ascii=False) + '\n', args.o, args.source)
    except SourceError as exc:
        parser.exit(1, f'{args.source}:{exc}\n')
    except (OSError, ValueError, RecursionError) as exc:
        parser.exit(1, f'{args.source}: {exc}\n')


if __name__ == '__main__':
    main()
