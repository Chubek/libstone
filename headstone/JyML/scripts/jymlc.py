"""CLI and SDK transport for the generated JyML frontend."""
import argparse
from base64 import b64encode
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from urllib.parse import quote

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parents[1] / "cornerstone/Amalgam8/SDK"))
import am8sdk


class SourceError(ValueError):
    """A diagnostic beginning with a line and column."""


def frontend(source, path, mode, optimize=False):
    command = [ROOT / 'build/parser', mode, path]
    if optimize:
        command.append('-O2')
    parsed = subprocess.run(command, input=source, capture_output=True)
    if parsed.returncode:
        if parsed.returncode == 1 and parsed.stderr:
            raise SourceError(parsed.stderr.decode().strip())
        raise ValueError("frontend process failed")
    return json.loads(parsed.stdout)


def format_type(types, root, quantified):
    variables = {}
    quantified = set(quantified)

    def render(key, context=0):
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
        if isinstance(ty, list):
            text = f'{render(ty[0], 1)} -> {render(ty[1])}'
            return f'({text})' if context else text
        kind = ty['kind']
        if kind == 'record':
            fields = [f'{name} : {render(field)}' for name, field in ty['fields']]
            if ty.get('open'):
                fields.append('..')
            return '{' + '; '.join(fields) + '}'
        args = ty['args']
        if kind == 'tuple':
            text = ' * '.join(render(item, 2) for item in args)
            return f'({text})' if context > 1 else text
        name = ty.get('name', kind)
        if not args:
            return name
        if len(args) == 1:
            return f'{render(args[0], 2)} {name}'
        return f"({', '.join(render(arg) for arg in args)}) {name}"

    return render(root)


def inference_report(typed):
    def names(pattern):
        kind = pattern['kind']
        if kind == 'name':
            yield pattern
            return
        children = pattern.get('children', [])
        if kind in ('field', 'constructor_pattern'):
            children = children[1:]
        if kind in ('annotated', 'or_pattern'):
            children = children[:1]
        for child in children:
            yield from names(child)

    def report(declaration):
        children = declaration.get('children', [])
        if declaration['kind'] in ('let_group', 'let_rec'):
            for binding in children:
                yield from report(binding)
        elif children and declaration['kind'] in ('let', 'let_pattern', 'let_function',
                                                   'let_annotated', 'external'):
            for name in names(children[0]):
                if 'type' in name and not name.get('private'):
                    ty = format_type(typed['types'], name['type'], name.get('quantified', []))
                    yield f"val {name['text']} : {ty}\n"

    return ''.join(line for decl in typed['tree'].get('children', []) for line in report(decl))


def prepare_unit(unit, aliases, output):
    if aliases:
        unit['exports'] = [[name, aliases[name]] if name in aliases else name
                           for name in unit['exports']]
    base = output.parent.resolve() if output else Path.cwd()
    dependencies = set()
    core_path = ROOT / 'runtime/core.mjs'
    core_url = None
    for imported in unit.get('imports', []):
        specifier = imported[1]
        if specifier == 'jyml:core':
            if core_url is None:
                encoded = b64encode(core_path.read_bytes()).decode('ascii')
                core_url = f'data:text/javascript;base64,{encoded}'
                dependencies.add(core_path)
            imported[1] = core_url
        elif Path(specifier).is_absolute():
            path = Path(specifier)
            dependencies.add(path)
            relative = quote(os.path.relpath(path, base))
            imported[1] = relative if relative.startswith('../') else f'./{relative}'
    return dependencies


def publish(text, output, source, dependencies=()):
    if not output:
        sys.stdout.buffer.write(text.encode('utf-8'))
        return
    destination = output.resolve()
    if destination == source.resolve() or any(destination == Path(path).resolve() for path in dependencies):
        raise ValueError("refusing to overwrite source")
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        out = Path(tmp) / 'output'
        out.write_text(text, encoding='utf-8')
        os.replace(out, output)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('source', type=Path)
    parser.add_argument('-o', type=Path)
    parser.add_argument('-O2', dest='optimize', action='store_true',
                        help='fold constants and remove dead pure bindings')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--check', action='store_true')
    mode.add_argument('--emit-amir', action='store_true')
    mode.add_argument('--emit-tokens', action='store_true', help='emit located tokens as JSON')
    mode.add_argument('--emit-ast', action='store_true', help='emit the located source AST as JSON')
    mode.add_argument('--infer', action='store_true', help='show inferred top-level binding types')
    mode.add_argument('--emit-typed-ir', action='store_true', help='emit resolved AST and types as JSON')
    mode.add_argument('--emit-anf', action='store_true', help='emit normalized functional IR as JSON')
    mode.add_argument('--emit-js-ast', action='store_true', help='emit the checked ECMAScript AST as JSON')
    args = parser.parse_args()
    try:
        source = args.source.read_bytes()
        dependencies = ()
        if args.emit_tokens:
            data = frontend(source, args.source, '--tokens')
        elif args.emit_ast:
            data = frontend(source, args.source, '--ast')
        elif args.infer or args.emit_typed_ir:
            data = frontend(source, args.source, '--typed')
            dependencies = data['sources']
            if args.infer:
                publish(inference_report(data), args.o, args.source, dependencies)
                return
        else:
            compiled = frontend(source, args.source, '--amir', args.optimize)
            data = compiled['unit']
            dependencies = set(compiled['sources'])
            if not args.emit_anf:
                dependencies.update(prepare_unit(data, compiled['aliases'], args.o))
                target = am8sdk.load_target(am8sdk.default_targets_dir(), 'JavaScript')
                if args.emit_js_ast:
                    data = am8sdk.functional_ast(data, target)
                else:
                    js = am8sdk.adapt(data, target)
                    if args.check:
                        return
                    if not args.emit_amir:
                        publish(js, args.o, args.source, dependencies)
                        return
        publish(json.dumps(data, indent=2, ensure_ascii=False) + '\n', args.o, args.source,
                dependencies)
    except SourceError as exc:
        parser.exit(1, f'{exc}\n')
    except (OSError, ValueError, RecursionError) as exc:
        parser.exit(1, f'{args.source}: {exc}\n')


if __name__ == '__main__':
    main()
