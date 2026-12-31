#!/usr/bin/env python3
"""LLSynth generator-time adapter and CCLog typed TAC lowering CLI."""
import argparse
import json
import sys

from archbe.irgen.llsynth import generate_artifacts, lower_cclog, read_tokens, _read, MAX_INPUT
from archbe.irgen import write_generated_directory
from archml.api import ArchMLError


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    gen = sub.add_parser("generate")
    gen.add_argument("representation")
    gen.add_argument("sources", nargs="*")
    gen.add_argument("--pipeline", action="store_true")
    gen.add_argument("--features", nargs="+")
    low = sub.add_parser("lower-cclog")
    low.add_argument("--model", required=True)
    low.add_argument("--tokens", default="-")
    low.add_argument("--arch", action="append", default=[])
    low.add_argument("--pipeline", action="store_true")
    low.add_argument("-o", "--output", required=True)
    low.add_argument("--force", action="store_true")
    args = parser.parse_args()
    try:
        if args.command == "generate":
            print(json.dumps(generate_artifacts(args.representation, args.sources, stages=args.pipeline,
                                                features=args.features), ensure_ascii=True))
        else:
            model = json.loads(_read(args.model))
            text = sys.stdin.buffer.read(MAX_INPUT+1) if args.tokens == "-" else _read(args.tokens)
            if len(text) > MAX_INPUT:
                raise ArchMLError("CCLog token byte limit")
            dependencies = {}
            files = lower_cclog(model, read_tokens(text.decode("utf-8")), args.arch, stages=args.pipeline, dependencies=dependencies)
            write_generated_directory(files, args.output, input_paths=[args.model, *dependencies] +
                                      ([] if args.tokens == "-" else [args.tokens]), force=args.force)
        return 0
    except (ArchMLError, OSError, UnicodeError, ValueError, TypeError, KeyError, RecursionError) as exc:
        print(f"archbe-llsynth: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
