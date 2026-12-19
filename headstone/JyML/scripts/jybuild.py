#!/usr/bin/env python3
"""Build a JyML project described by a strict JSON Jyfile."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import re
import subprocess
import sys

sys.dont_write_bytecode = True
from jymlc import ROOT

NAME = re.compile(r"[A-Za-z][A-Za-z0-9_-]*\Z")


def unique(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate manifest key: {key}")
        result[key] = value
    return result


def contained(root, spelling):
    if not isinstance(spelling, str) or not spelling or Path(spelling).is_absolute():
        raise ValueError("manifest paths must be relative")
    path = (root / spelling).resolve()
    if root not in path.parents:
        raise ValueError(f"path escapes project: {spelling}")
    return path


def project(manifest):
    root = manifest.parent.resolve()
    data = json.loads(manifest.read_text(encoding="utf-8"), object_pairs_hook=unique)
    if not isinstance(data, dict) or set(data) - {"name", "targets"}:
        raise ValueError("Jyfile requires name and targets")
    if not isinstance(data.get("name"), str) or not NAME.fullmatch(data["name"]):
        raise ValueError("invalid project name")
    targets = data.get("targets")
    if not isinstance(targets, dict) or not targets:
        raise ValueError("targets must be a nonempty object")
    parsed = {}
    outputs = set()
    for name, spec in targets.items():
        if not NAME.fullmatch(name) or not isinstance(spec, dict) or set(spec) - {"entry", "output", "kind", "optimize"}:
            raise ValueError(f"invalid target: {name}")
        entry = contained(root, spec.get("entry"))
        output = contained(root, spec.get("output"))
        kind = spec.get("kind", "module")
        optimize = spec.get("optimize", False)
        if entry.suffix != ".jyml" or not entry.is_file():
            raise ValueError(f"{name}: entry must be an existing .jyml file")
        if kind not in ("module", "html", "test") or type(optimize) is not bool:
            raise ValueError(f"{name}: invalid target kind or optimize flag")
        if output.suffix != (".html" if kind == "html" else ".mjs"):
            raise ValueError(f"{name}: output extension does not match kind")
        if root / "build" not in output.parents or output in outputs:
            raise ValueError(f"{name}: output must be unique and under build/")
        outputs.add(output)
        parsed[name] = (entry, output, kind, optimize)
    return root, parsed


def compile_target(target, check=False):
    entry, output, kind, optimize = target
    command = [sys.executable, ROOT / "scripts/jymlc.py"]
    if optimize:
        command.append("-O2")
    if check and kind != "html":
        command.append("--check")
    else:
        if kind == "html":
            command.append("--html")
        if check:
            # Exercise HTML's external-import validation without writing a file.
            return subprocess.run([*command, entry], stdout=subprocess.DEVNULL).returncode
        output.parent.mkdir(parents=True, exist_ok=True)
        command += ["-o", output]
    return subprocess.run([*command, entry]).returncode


def main():
    parser = argparse.ArgumentParser(prog="jybuild", description=__doc__)
    parser.add_argument("-f", "--file", type=Path, default=Path("Jyfile"))
    parser.add_argument("-j", "--jobs", type=int, default=1)
    parser.add_argument("command", choices=["build", "check", "run", "test", "clean", "list"])
    parser.add_argument("targets", nargs="*")
    args = parser.parse_args()
    if not 1 <= args.jobs <= 64:
        parser.error("--jobs must be between 1 and 64")
    try:
        root, targets = project(args.file)
        names = args.targets or ([n for n, t in targets.items() if t[2] == "test"] if args.command == "test" else list(targets))
        if not names or len(set(names)) != len(names) or any(n not in targets for n in names):
            raise ValueError("select distinct existing targets")
        selected = [targets[n] for n in names]
        if args.command == "list":
            for name in names:
                print(name, targets[name][2], targets[name][1].relative_to(root))
            return
        if args.command == "clean":
            for _, output, _, _ in selected:
                output.unlink(missing_ok=True)
            return
        if args.command == "run" and (len(selected) != 1 or selected[0][2] == "html"):
            raise ValueError("run needs one module or test target")
        if args.command == "test" and any(t[2] != "test" for t in selected):
            raise ValueError("test accepts only test targets")
        with ThreadPoolExecutor(max_workers=args.jobs) as executor:
            statuses = list(executor.map(lambda t: compile_target(t, args.command == "check"), selected))
        if any(statuses):
            return 1
        if args.command in ("run", "test"):
            for _, output, _, _ in selected:
                if subprocess.run(["node", "--enable-source-maps", output], cwd=root).returncode:
                    return 1
        return 0
    except (OSError, ValueError, TypeError) as exc:
        parser.exit(1, f"jybuild: {exc}\n")


if __name__ == "__main__":
    sys.exit(main())
