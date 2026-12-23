#!/usr/bin/env python3
"""Convert CMake's configured File API graph into explicit Beeld actions.

Configuration resolves CMake conditionals, variables and subdirectories. The
converter preserves per-source flags and link command fragments. Generated
sources and utility targets require a CMake generation step and are diagnosed.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import shlex
import subprocess
import sys


def quoted(value: str) -> str:
    return json.dumps(value, ensure_ascii=False)


def array(values: list[str]) -> str:
    return "[" + ", ".join(quoted(v) for v in values) + "]"


def convert(source: Path, build: Path, output: Path, defines: list[str], targets: list[str]) -> None:
    query = build / ".cmake/api/v1/query"
    query.mkdir(parents=True, exist_ok=True)
    (query / "codemodel-v2").touch()
    subprocess.run(["cmake", "-S", str(source), "-B", str(build), *["-D" + d for d in defines]], check=True)
    reply = build / ".cmake/api/v1/reply"
    index = json.loads(sorted(reply.glob("index-*.json"))[-1].read_text())
    model = json.loads((reply / index["reply"]["codemodel-v2"]["jsonFile"]).read_text())
    configuration = model["configurations"][0]
    graph = {}
    for entry in configuration["targets"]:
        graph[entry["id"]] = json.loads((reply / entry["jsonFile"]).read_text())
    by_name = {t["name"]: key for key, t in graph.items()}
    supported = {"EXECUTABLE", "STATIC_LIBRARY", "SHARED_LIBRARY", "MODULE_LIBRARY", "OBJECT_LIBRARY"}
    needed: set[str] = set()

    def visit(key: str) -> None:
        if key in needed:
            return
        target = graph[key]
        if target["type"] not in supported:
            raise ValueError(f"{target['name']}: {target['type']} requires a CMake generation step")
        needed.add(key)
        for dep in target.get("dependencies", []):
            visit(dep["id"])

    for name in targets or [t["name"] for t in graph.values() if t["type"] in supported]:
        if name not in by_name:
            raise ValueError(f"unknown CMake target: {name}")
        visit(by_name[name])
    cache = {}
    for line in (build / "CMakeCache.txt").read_text().splitlines():
        if "=" in line and ":" in line and not line.startswith(("#", "//")):
            name, value = line.split("=", 1)
            cache[name.split(":", 1)[0]] = value
    output.parent.mkdir(parents=True, exist_ok=True)
    root = output.parent.resolve()
    artifacts: dict[str, str] = {}
    for key in needed:
        for artifact in graph[key].get("artifacts", []):
            original = (build / artifact["path"]).resolve()
            artifacts[str(original)] = str(root / "build/direct" / original.name)

    def action(kind: str, argv: list[str], inputs: list[str], outputs: list[str], depfile: str = "") -> list[str]:
        return [f"        action {quoted(kind)} {{", f"            argv = {array(argv)}",
                f"            cwd = {quoted(str(build))}", f"            inputs = {array(inputs)}",
                f"            outputs = {array(outputs)}", *([f"            depfile = {quoted(depfile)}"] if depfile else []), "        }"]

    name = configuration["projects"][0]["name"] if configuration.get("projects") else source.name
    lines = ["# Configured graph imported by CMake2DOMBuild; regenerate after CMake changes.",
             f"project {quoted(name)} {{"]
    for key in sorted(needed, key=lambda k: graph[k]["name"]):
        target = graph[key]
        groups = target.get("compileGroups", [])
        lines += [f"    builtlet {quoted(target['name'])} {{", '        kind = "custom"',
                  "        dependencies = " + array([graph[d["id"]]["name"] for d in target.get("dependencies", []) if d["id"] in needed])]
        objects = []
        headers = [str((source / s["path"]).resolve()) for s in target.get("sources", [])
                   if "compileGroupIndex" not in s and not s.get("isGenerated") and Path(s["path"]).suffix in {".h", ".hpp", ".hh", ".hxx"}]
        for i, entry in enumerate(target.get("sources", [])):
            if "compileGroupIndex" not in entry:
                continue
            if entry.get("isGenerated"):
                raise ValueError(f"{target['name']}: generated source {entry['path']} requires CMake")
            group = groups[entry["compileGroupIndex"]]
            language = group["language"]
            if language not in {"C", "CXX"}:
                raise ValueError(f"{target['name']}: unsupported language {language}")
            compiler = cache.get(f"CMAKE_{language}_COMPILER", "c++" if language == "CXX" else "cc")
            flags = [v for f in group.get("compileCommandFragments", []) for v in shlex.split(f["fragment"])]
            for include in group.get("includes", []):
                flags += (["-isystem", include["path"]] if include.get("isSystem") else ["-I" + include["path"]])
            flags += ["-D" + d["define"] for d in group.get("defines", [])]
            path = str((source / entry["path"]).resolve())
            obj = str(root / "build/tmp" / target["name"] / f"{i}.o")
            objects.append(obj)
            depfile = obj + ".d"
            lines += action("compile", [compiler, *flags, "-c", path, "-o", obj, "-MMD", "-MF", depfile, "-MQ", obj], [path, *headers], [obj, depfile], depfile)
        target_outputs = [artifacts[str((build / a["path"]).resolve())] for a in target.get("artifacts", [])]
        if target["type"] == "OBJECT_LIBRARY":
            target_outputs = objects
        elif target_outputs:
            dest = target_outputs[0]
            if target["type"] == "STATIC_LIBRARY":
                lines += action("archive", [cache.get("CMAKE_AR", "ar"), "rcs", dest, *objects], objects, [dest])
            else:
                language = target.get("link", {}).get("language", "CXX")
                compiler = cache.get(f"CMAKE_{language}_COMPILER", "c++" if language == "CXX" else "cc")
                flags = []
                libraries = []
                for fragment in target.get("link", {}).get("commandFragments", []):
                    for value in shlex.split(fragment["fragment"]):
                        replacement = artifacts.get(str((build / value).resolve()), value)
                        flags.append(replacement)
                        if replacement != value:
                            libraries.append(replacement)
                lines += action("link", [compiler, *objects, "-o", dest, *flags], [*objects, *libraries], [dest])
        lines += ["        outputs = " + array(target_outputs), "    }"]
    lines += ["    default = " + array(targets or sorted(graph[k]["name"] for k in needed)), "}", ""]
    output.write_text("\n".join(lines))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?", default=Path.cwd())
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument("--output", "-o", type=Path)
    parser.add_argument("--define", "-D", action="append", default=[])
    parser.add_argument("--target", action="append", default=[])
    parser.add_argument("--force", action="store_true")
    args = parser.parse_args()
    source = args.source.resolve()
    build = (args.build_dir or source / "build/cmake-import").resolve()
    output = (args.output or source / "DOMBuildFile").resolve()
    if output.exists() and not args.force:
        parser.error(f"output exists: {output}; use --force")
    try:
        convert(source, build, output, args.define, args.target)
    except (ValueError, OSError, KeyError, subprocess.CalledProcessError) as error:
        print(f"CMake2DOMBuild: {error}", file=sys.stderr)
        return 1
    print(output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
