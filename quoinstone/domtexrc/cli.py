"""Command line interface for domtexrc."""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

from . import __version__
from .dsl import load_rc
from .packages import (install_package, list_installed, packages_from_model,
                       validate)


def find_rc(explicit: str | None) -> Path:
    if explicit:
        return Path(explicit)
    candidate = Path("DOMTeXrc")
    if candidate.is_file():
        return candidate
    raise SystemExit("no DOMTeXrc given (use -f) and ./DOMTeXrc not found")


def parse_defines(items: list[str]) -> dict[str, str]:
    defines: dict[str, str] = {}
    for item in items or []:
        if "=" not in item:
            raise SystemExit(f"bad --define {item!r}, want KEY=VALUE")
        key, value = item.split("=", 1)
        defines[key.strip()] = value
    return defines


def cmd_show(rc: Path, defines: dict[str, str]) -> int:
    model, _ = load_rc(rc, defines)
    print(json.dumps(model, indent=2))
    return 0


def cmd_validate(rc: Path, defines: dict[str, str]) -> int:
    try:
        model, _ = load_rc(rc, defines)
    except Exception as exc:  # noqa: BLE001 — report any Tcl failure
        print(f"{rc}: parse error: {exc}", file=sys.stderr)
        return 1
    _, entries = packages_from_model(model)
    errors = validate(entries)
    if errors:
        for error in errors:
            print(f"{rc}: {error}", file=sys.stderr)
        return 1
    print(f"{rc}: OK "
          f"({len(entries)} package(s), "
          f"{len(model.get('commands', {}))} command(s))")
    return 0


def cmd_list(rc: Path, defines: dict[str, str]) -> int:
    model, _ = load_rc(rc, defines)
    _, entries = packages_from_model(model)
    for pkg in entries:
        where = pkg.origin or pkg.path
        print(f"{pkg.kind:6} {pkg.name} {where}"
              + (f" @{pkg.ref}" if pkg.ref else ""))
    return 0


def cmd_install(rc: Path, defines: dict[str, str], cache: Path | None,
                jobs: list[str] | None) -> int:
    model, interp = load_rc(rc, defines)
    rc_dir = rc.resolve().parent
    pkgdir, entries = packages_from_model(model)
    errors = validate(entries)
    if errors:
        for error in errors:
            print(f"{rc}: {error}", file=sys.stderr)
        return 1
    wanted = set(jobs or [])
    if wanted:
        missing = wanted - {p.name for p in entries}
        if missing:
            print(f"unknown package(s): {', '.join(sorted(missing))}",
                  file=sys.stderr)
            return 1
        entries = [p for p in entries if p.name in wanted]
    install_dir = rc_dir / pkgdir
    cache_dir = Path(cache) if cache else rc_dir / ".domtexrc-cache"
    failed = 0
    for pkg in entries:
        try:
            manifest = install_package(pkg, rc_dir, install_dir, cache_dir)
            print(f"installed {pkg.name} "
                  f"({len(manifest['files'])} file(s)) -> "
                  f"{install_dir / 'packages' / pkg.name}")
        except Exception as exc:  # noqa: BLE001 — keep installing the rest
            print(f"failed {pkg.name}: {exc}", file=sys.stderr)
            failed += 1
    _ = interp
    return 1 if failed else 0


def cmd_run(rc: Path, defines: dict[str, str], name: str) -> int:
    model, _ = load_rc(rc, defines)
    commands = model.get("commands", {}) or {}
    if name not in commands:
        print(f"no command {name!r} "
              f"(have: {', '.join(sorted(commands)) or 'none'})",
              file=sys.stderr)
        return 1
    script = commands[name]
    if isinstance(script, list):
        script = " ".join(str(w) for w in script)
    print(f"+ {script}")
    proc = subprocess.run(script, shell=True, cwd=rc.resolve().parent)
    return proc.returncode


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="domtexrc",
        description="DOMTeX project descriptors and package manager.")
    parser.add_argument("--version", action="version",
                        version=f"%(prog)s {__version__}")
    parser.add_argument("-f", "--rc", default=None,
                        help="DOMTeXrc file (default: ./DOMTeXrc)")
    parser.add_argument("-D", "--define", action="append", default=[],
                        help="Tcl variable override KEY=VALUE")
    parser.add_argument("--cache-dir", default=None,
                        help="download/checkout cache directory")
    sub = parser.add_subparsers(dest="cmd", required=True)
    sub.add_parser("show", help="print the parsed model as JSON")
    sub.add_parser("validate", help="check the rc file")
    sub.add_parser("list", help="list declared packages")
    install = sub.add_parser("install", help="fetch and install packages")
    install.add_argument("names", nargs="*",
                         help="package(s) to install (default: all)")
    run = sub.add_parser("run", help="run a commands-block entry")
    run.add_argument("name", help="command name")
    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    rc = find_rc(args.rc)
    defines = parse_defines(args.define)
    if args.cmd == "show":
        return cmd_show(rc, defines)
    if args.cmd == "validate":
        return cmd_validate(rc, defines)
    if args.cmd == "list":
        return cmd_list(rc, defines)
    if args.cmd == "install":
        return cmd_install(rc, defines, args.cache_dir, args.names)
    if args.cmd == "run":
        return cmd_run(rc, defines, args.name)
    return 2
