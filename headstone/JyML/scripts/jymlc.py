"""Lower parser reductions into the Amalgam8 SDK's checked functional profile."""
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


def lower(source):
    parsed = subprocess.run([ROOT / 'build/parser'], input=source, capture_output=True)
    if parsed.returncode:
        raise ValueError(parsed.stderr.decode().strip() or "parser failed")
    bindings, stack = [], []
    for line in parsed.stdout.decode().splitlines():
        op, _, arg = line.partition(' ')
        if op == 'bind':
            key = arg
        elif op == 'end':
            value, = stack
            bindings.append([key, value])
            stack.clear()
        elif op in ('+', '-', '*', '/'):
            rhs = stack.pop()
            stack.append(['binary', op, stack.pop(), rhs])
        else:
            stack.append([op, arg == 'true' if op == 'bool' else arg])
    return dict(source_semantics='functional-v1', bindings=bindings,
                exports=[name for name, _ in bindings])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('source', type=Path)
    parser.add_argument('-o', type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--check', action='store_true')
    mode.add_argument('--emit-amir', action='store_true')
    args = parser.parse_args()
    try:
        unit = lower(args.source.read_bytes())
        target = am8sdk.load_target(am8sdk.default_targets_dir(), 'JavaScript')
        js = am8sdk.adapt(unit, target)
        if args.check:
            return
        text = json.dumps(unit, indent=2) + '\n' if args.emit_amir else js
        if not args.o:
            sys.stdout.write(text)
            return
        if args.o.resolve() == args.source.resolve():
            raise ValueError("refusing to overwrite source")
        with tempfile.TemporaryDirectory(dir=args.o.parent) as tmp:
            out = Path(tmp) / 'output'
            out.write_text(text, encoding='utf-8')
            os.replace(out, args.o)
    except (OSError, ValueError, RecursionError) as exc:
        parser.exit(1, f'{args.source}: {exc}\n')


if __name__ == '__main__':
    main()
