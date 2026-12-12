"""Command-line interface for the Amalgam8 adapter (``python -m am8sdk``)."""

import argparse
import json
import pathlib
import sys

from .exact import lower_exact_int
from .miniml import parse_miniml

from . import (
    __version__, adapt, adapt_file, default_schema_path, default_targets_dir,
    load_paradigm, load_target, list_paradigms, list_targets, parse_am8,
    validate_all,
)


def _targets_dir(args):
    return pathlib.Path(args.targets) if args.targets else default_targets_dir()


def cmd_targets(args):
    d = _targets_dir(args)
    for tid in list_targets(d):
        try:
            target = load_target(d, tid, schema=None)
            print(f"{tid}\t{target.data['display']}\t{target.data['paradigm']}"
                  f"\t{target.data['extension']}")
        except Exception as exc:  # noqa: BLE001 - surface per-target load errors
            print(f"{tid}\tERROR: {exc}")
    return 0


def cmd_paradigms(args):
    d = _targets_dir(args)
    for pid in list_paradigms(d):
        try:
            p = load_paradigm(d, pid)
            print(f"{pid}\t{p.data['display']}\t{p.data['evaluation']}")
        except Exception as exc:  # noqa: BLE001
            print(f"{pid}\tERROR: {exc}")
    return 0


def cmd_validate(args):
    d = _targets_dir(args)
    schema_path = args.schema or default_schema_path(d)
    result = validate_all(d, schema_path=schema_path)
    print(f"targets:   {', '.join(result['targets']) or '(none)'}")
    print(f"paradigms: {', '.join(result['paradigms']) or '(none)'}")
    if result["problems"]:
        for problem in result["problems"]:
            print(f"  problem: {problem}", file=sys.stderr)
        print(f"FAILED: {len(result['problems'])} problem(s)", file=sys.stderr)
        return 1
    print(f"OK: {len(result['targets'])} targets, "
          f"{len(result['paradigms'])} paradigms validated.")
    return 0


def cmd_adapt(args):
    d = _targets_dir(args)
    if args.semantics == "exact-int" and args.from_am8:
        raise ValueError("--from-am8 has C semantics; provide MiniML or exact-int AMIR")
    if args.semantics == "syntax" and args.from_ml:
        raise ValueError("--from-ml requires exact-int semantics")
    text = pathlib.Path(args.input).read_text(encoding="utf-8")
    if args.from_am8:
        amir = parse_am8(text)
    elif args.from_ml:
        amir = parse_miniml(text, args.input)
    else:
        amir = json.loads(text)
    target = load_target(d, args.target, schema=None)
    paradigm = load_paradigm(d, target.data["paradigm"])
    functional = isinstance(amir, dict) and amir.get("source_semantics") == "functional-v1"
    if args.semantics and functional != (args.semantics == "functional-v1"):
        raise ValueError("functional-v1 requires matching source semantics")
    if args.from_ml or args.semantics == "exact-int":
        amir = lower_exact_int(amir, target)
    source = adapt(amir, target, paradigm)
    if args.output:
        pathlib.Path(args.output).write_text(source, encoding="utf-8")
        print(f"wrote {args.output} ({target.data['extension']})", file=sys.stderr)
    else:
        sys.stdout.write(source)
    return 0


def build_parser():
    parser = argparse.ArgumentParser(
        prog="am8sdk",
        description="Amalgam8 language adapter SDK")
    parser.add_argument("--version", action="version", version=f"am8sdk {__version__}")
    parser.add_argument("--targets", metavar="DIR",
                        help="targets directory (default: ../targets, or $AM8_TARGETS)")
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("targets", help="list target descriptions").set_defaults(func=cmd_targets)

    sub.add_parser("paradigms", help="list paradigm interfaces").set_defaults(func=cmd_paradigms)

    v = sub.add_parser("validate", help="validate all .t/.ti and cross-references")
    v.add_argument("--schema", metavar="PATH", help="path to target.schema.json@v1")
    v.set_defaults(func=cmd_validate)

    a = sub.add_parser("adapt", help="render AMIR (or .am8) into a target language")
    a.add_argument("--target", "-t", required=True, help="target id, e.g. python")
    modes = a.add_mutually_exclusive_group()
    modes.add_argument("--from-am8", action="store_true",
                       help="treat INPUT as .am8 source instead of AMIR JSON")
    modes.add_argument("--from-ml", action="store_true",
                       help="parse the MiniML exact-Int/Bool profile (Node only)")
    a.add_argument("--semantics", choices=("syntax", "exact-int", "functional-v1"), default=None,
                   help="select syntax, exact-int or checked functional ES modules")
    a.add_argument("input", metavar="INPUT", help="AMIR .json or .am8 file")
    a.add_argument("-o", "--output", metavar="OUT", help="write to OUT instead of stdout")
    a.set_defaults(func=cmd_adapt)
    return parser


def main(argv=None):
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        return args.func(args)
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"am8sdk: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
