#!/usr/bin/env python3
"""CLI and SDK transport for the generated JyML frontend."""
import argparse
from base64 import b64encode
from hashlib import sha256
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from urllib.parse import quote

ROOT = Path(__file__).resolve().parents[1]
VERSION = '1.0.0'


def javascript_target():
    sdk = ROOT / 'am8/SDK'
    if not sdk.is_dir():
        sdk = ROOT.parents[1] / 'cornerstone/Amalgam8/SDK'
    sys.path.insert(0, str(sdk))
    sys.dont_write_bytecode = True
    import am8sdk
    return am8sdk, am8sdk.load_target(am8sdk.default_targets_dir(), 'JavaScript')


class SourceError(ValueError):
    """A diagnostic beginning with a line and column."""


def frontend(source, path, mode, optimize=False, extra=()):
    command = [ROOT / 'build/parser', mode, path, *extra]
    if optimize:
        command.append('-O2')
    parsed = subprocess.run(command, input=source, capture_output=True,
                            env=dict(os.environ, JYML_STDLIB=str(ROOT / "stdlib")))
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


def pattern_names(pattern):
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
        yield from pattern_names(child)


def binding_names(declaration):
    children = declaration.get('children', [])
    if declaration['kind'] in ('let_group', 'let_rec'):
        for binding in children:
            yield from binding_names(binding)
    elif children and declaration['kind'] in ('let', 'let_pattern', 'let_function',
                                               'let_annotated', 'external'):
        yield from pattern_names(children[0])


def binding_type(typed, name):
    return format_type(typed['types'], name['type'], name.get('quantified', []))


def inference_report(typed):
    return ''.join(f"val {name['text']} : {binding_type(typed, name)}\n"
                   for decl in typed['tree'].get('children', []) for name in binding_names(decl)
                   if 'type' in name and not name.get('private'))


def bundled_runtime(specifier):
    """Only compiler-shipped, dependency-free ES modules may be embedded."""
    if specifier == 'jyml:core':
        return ROOT / 'runtime/core.mjs'
    if Path(specifier).is_absolute():
        path = Path(specifier).resolve()
        for name in ('stdlib.mjs', 'portable.mjs', 'wasm.mjs', 'webgpu.mjs'):
            if path == (ROOT / 'runtime' / name).resolve():
                return path
    return None


def hatch_module(specifier, signature):
    """Translate a compiler-generated hatch import into a static ES module.
    Check ECMAScript syntax without executing user code.
    """
    if not specifier.startswith("jyml:js:"):
        return None
    body = specifier[len("jyml:js:"):]
    if not isinstance(signature, list) or len(signature) != 2 or signature[0] != "unit":
        raise ValueError("invalid compiler-generated hatch signature")
    # Keep compiler-private bindings out of the user's lexical body. The
    # primitive ABI is checked at the hatch boundary and returned closures.
    check = """function jymlHatchCheck(value,type) {
      if (Array.isArray(type)) {
        if (typeof value !== "function") throw new TypeError("JyML hatch: expected function");
        return arg => jymlHatchCheck(value(jymlHatchCheck(arg,type[0])),type[1]);
      }
      const valid = type === "int" ? typeof value === "bigint" :
        type === "bool" ? typeof value === "boolean" :
        type === "string" ? typeof value === "string" :
        type === "unit" ? value === undefined :
        type === "Float" ? typeof value === "number" :
        type === "Bytes" ? value instanceof Uint8Array :
        type === "Char" ? typeof value === "string" && Array.from(value).length === 1 : true;
      if (!valid) throw new TypeError("JyML hatch: expected " + type);
      return value;
    }
    """
    code = ("function jymlHatchBody() {\n" + body + "\n}\n" + check +
            "export const hatch = () => jymlHatchCheck(jymlHatchBody(), " +
            json.dumps(signature[1], ensure_ascii=True) + ");\n")
    try:
        checked = subprocess.run(["node", "--input-type=module", "--check"],
                                 input=code, text=True, capture_output=True, timeout=10)
    except subprocess.TimeoutExpired as exc:
        raise ValueError("JavaScript hatch syntax check timed out") from exc
    if checked.returncode:
        raise ValueError("invalid JavaScript hatch: " + checked.stderr.strip())
    return "data:text/javascript;base64," + b64encode(code.encode("utf-8")).decode("ascii")


def prepare_unit(unit, aliases, output, previous=None):
    if aliases:
        unit['exports'] = [[name, aliases[name]] if name in aliases else name
                           for name in unit['exports']]
    base = output.parent.resolve() if output else Path.cwd()
    dependencies = set()
    embedded = {}
    for imported in unit.get('imports', []):
        specifier = imported[1]
        hatch = hatch_module(specifier, imported[3])
        if hatch is not None:
            imported[1] = hatch
            continue
        path = bundled_runtime(specifier)
        if path is not None:
            if path not in embedded:
                encoded = b64encode(path.read_bytes()).decode('ascii')
                embedded[path] = f'data:text/javascript;base64,{encoded}'
                dependencies.add(path)
            imported[1] = embedded[path]
        elif Path(specifier).is_absolute():
            path = Path(specifier)
            dependencies.add(path)
            if previous is not None:
                imported[1] = path.as_uri()
            else:
                relative = quote(os.path.relpath(path, base))
                imported[1] = relative if relative.startswith('../') else f'./{relative}'
        elif previous is not None and specifier == 'jyml:repl':
            imported[1] = previous.as_uri()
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


def standalone_html(js):
    # The module URL contains only base64 characters, so neither the program
    # nor its source map can terminate the HTML script element.
    module = b64encode(js.encode('utf-8')).decode('ascii')
    return ('<!doctype html>\n'
            '<html lang="en">\n'
            '<meta charset="utf-8">\n'
            '<title>JyML</title>\n'
            '<body>\n'
            f'<script type="module">import "data:text/javascript;base64,{module}";</script>\n'
            '</body>\n'
            '</html>\n')


def repl_phrases():
    pending = []
    has_separator = False
    interactive = sys.stdin.isatty()
    if interactive:
        print(f'JyML {VERSION} — end each submission with ;;, or enter :quit.')
    while True:
        if interactive:
            print('.. ' if pending else 'jyml> ', end='', flush=True)
        line = sys.stdin.readline()
        if not line:
            if pending:
                yield ''.join(pending)
            return
        if not pending and line.strip() == ':quit':
            return
        pending.append(line)
        has_separator = has_separator or ';;' in line
        if not has_separator:
            continue
        phrase = ''.join(pending)
        try:
            tokens = frontend(phrase.encode('utf-8'), '<repl>', '--tokens')
        except SourceError as exc:
            if str(exc).split(': ', 1)[-1].startswith('unterminated '):
                continue
        else:
            if len(tokens) < 2 or tokens[-2]['kind'] != 'SEP':
                continue
        yield phrase
        pending.clear()
        has_separator = False


def repl_report(compiled, start):
    results = {int(offset): name for name, offset in compiled['results']}
    phrases = {offset for offset in compiled['phrases'] if offset >= start}
    for declaration in compiled['tree'].get('children', []):
        if declaration.get('sourcePath') or declaration['span'][0] not in phrases:
            continue
        for name in binding_names(declaration):
            if 'type' not in name:
                continue
            ty = binding_type(compiled, name)
            offset, end = name['span'][:2]
            if offset == end:
                yield results[offset], f'- : {ty}'
            else:
                yield None, f"val {name.get('sourceText', name['text'])} : {ty}"


def worker_request(process, responses, request):
    process.stdin.write(json.dumps(request) + '\n')
    process.stdin.flush()
    reply = responses.readline()
    if not reply:
        raise ValueError('Node.js REPL worker exited')
    return json.loads(reply)


def repl(output_dir, process, responses):
    am8sdk, target = javascript_target()
    display = '<repl>'
    transcript = b''
    previous = output_dir / 'empty.mjs'
    slots = 0
    sources = {}
    ok = True
    parent_module = (Path.cwd() / '<repl>.mjs').as_uri()
    for number, phrase in enumerate(repl_phrases()):
        submission = transcript + phrase.encode('utf-8')
        try:
            for path, digest in sources.items():
                if sha256(path.read_bytes()).digest() != digest:
                    raise ValueError(f'imported source changed: {path}; start a new REPL session')
            compiled = frontend(submission, display, '--repl', extra=(str(slots),))
            compiled_sources = {Path(path): sha256(Path(path).read_bytes()).digest()
                                for path in compiled['sources'][1:]}
            if any(compiled_sources.get(path) != digest for path, digest in sources.items()):
                raise ValueError('imported sources changed; start a new REPL session')
            module = output_dir / f'submission-{number}.mjs'
            unit = compiled['unit']
            bare = [item for item in unit.get('imports', [])
                    if item[1] not in ('jyml:repl', 'jyml:core') and not Path(item[1]).is_absolute()]
            if bare:
                response = worker_request(process, responses,
                                          {'resolve': [item[1] for item in bare], 'parent': parent_module})
                if 'error' in response:
                    raise ValueError(response['error'])
                for item, resolved in zip(bare, response['resolved']):
                    item[1] = resolved
            prepare_unit(unit, compiled['aliases'], module, previous)
            module.write_text(am8sdk.adapt(unit, target), encoding='utf-8')
            reports = list(repl_report(compiled, len(transcript)))
        except SourceError as exc:
            print(exc, file=sys.stderr)
            ok = False
            continue
        except (OSError, ValueError, RecursionError) as exc:
            print(f'{display}: {exc}', file=sys.stderr)
            ok = False
            continue
        request = {'module': module.as_uri(), 'results': [name for name, _ in reports if name]}
        response = worker_request(process, responses, request)
        if 'error' in response:
            print(f'{display}: {response["error"]}', file=sys.stderr)
            ok = False
            continue
        transcript, previous, slots, sources = submission, module, compiled['slots'], compiled_sources
        values = iter(response['values'])
        for name, report in reports:
            print(f'{report} = {next(values)}' if name else report, flush=True)
    return ok


def run_repl():
    with tempfile.TemporaryDirectory(prefix='jyml-repl-') as temporary:
        read_fd, write_fd = os.pipe()
        with os.fdopen(read_fd, encoding='utf-8') as responses:
            try:
                process = subprocess.Popen(
                    ['node', '--enable-source-maps', '--unhandled-rejections=warn',
                     '--experimental-import-meta-resolve',
                     ROOT / 'scripts/repl.mjs', str(write_fd)],
                    stdin=subprocess.PIPE, text=True, encoding='utf-8', pass_fds=(write_fd,))
            finally:
                os.close(write_fd)
            try:
                return repl(Path(temporary), process, responses)
            finally:
                process.terminate()
                process.wait()
                process.stdin.close()


def main():
    parser = argparse.ArgumentParser(
        prog='jymlc', description='Compile JyML source to an ECMAScript module.')
    parser.add_argument('source', type=Path, nargs='?', help='input .jyml file')
    parser.add_argument('-o', metavar='FILE', type=Path, help='write output to FILE (default: stdout)')
    parser.add_argument('--version', action='version', version=f'%(prog)s {VERSION}')
    parser.add_argument('-O2', dest='optimize', action='store_true',
                        help='fold constants and remove dead pure bindings')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--check', action='store_true', help='check the source without emitting output')
    mode.add_argument('--emit-amir', action='store_true', help='emit replayable functional-v1 AMIR as JSON')
    mode.add_argument('--emit-tokens', action='store_true', help='emit located tokens as JSON')
    mode.add_argument('--emit-ast', action='store_true', help='emit the located source AST as JSON')
    mode.add_argument('--infer', action='store_true', help='show inferred top-level binding types')
    mode.add_argument('--emit-typed-ir', action='store_true', help='emit resolved AST and types as JSON')
    mode.add_argument('--emit-anf', action='store_true', help='emit normalized functional IR as JSON')
    mode.add_argument('--emit-js-ast', action='store_true', help='emit the checked ECMAScript AST as JSON')
    mode.add_argument('--html', action='store_true', help='emit standalone HTML with embedded modules')
    mode.add_argument('--repl', action='store_true', help='start a persistent JyML session in Node.js')
    args = parser.parse_args()
    if args.repl:
        if args.source or args.o or args.optimize:
            parser.error('--repl cannot be combined with a source file, -o, or -O2')
        try:
            if not run_repl() and not sys.stdin.isatty():
                parser.exit(1)
        except KeyboardInterrupt:
            parser.exit(130)
        except (OSError, ValueError, RecursionError) as exc:
            parser.exit(1, f'<repl>: {exc}\n')
        return
    if args.source is None:
        parser.error('the following arguments are required: source')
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
                if args.html and any(bundled_runtime(item[1]) is None and not item[1].startswith('jyml:js:') for item in data.get('imports', [])):
                    raise ValueError("--html cannot embed external JavaScript modules; emit an ES module instead")
                dependencies.update(prepare_unit(data, compiled['aliases'], args.o))
                am8sdk, target = javascript_target()
                if args.emit_js_ast:
                    data = am8sdk.functional_ast(data, target)
                else:
                    js = am8sdk.adapt(data, target)
                    if args.check:
                        return
                    if not args.emit_amir:
                        publish(standalone_html(js) if args.html else js, args.o, args.source, dependencies)
                        return
        publish(json.dumps(data, indent=2, ensure_ascii=False) + '\n', args.o, args.source,
                dependencies)
    except SourceError as exc:
        parser.exit(1, f'{exc}\n')
    except (OSError, ValueError, RecursionError) as exc:
        parser.exit(1, f'{args.source}: {exc}\n')


if __name__ == '__main__':
    main()
