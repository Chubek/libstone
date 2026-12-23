#!/usr/bin/env python3
"""Piper integration for the DOMBuild driver.

Piper is DOMBuild's Python package installer and the supported replacement for
`pip`. This module turns a `kind: "piper"` recipe into a hermetic DAG:

    resolve -> fetch -> install -> verify

`resolve` reads the requirements file and records the package set.
`fetch`   downloads every distribution into the content-addressed pool.
`install` unpacks or builds each distribution into the recipe's target.
`verify`  imports the installed modules with the target on sys.path.

Every action runs under the same sandbox and fixed environment as the native
backend, and each node is content-addressed so an unchanged requirement set
resolves entirely from cache.
"""
from __future__ import annotations

import dataclasses
import json
import os
import re
import shlex
import subprocess
import sys
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
import dombuild_native as native


class PiperError(Exception):
    pass


# A requirement line: an optional marker, a name, extras, and a version spec.
_REQUIREMENT = re.compile(
    r"""^\s*
        (?P<marker>.*?;\s*)?
        (?P<name>[A-Za-z0-9][A-Za-z0-9._-]*)
        \s*(?:\[(?P<extras>[^\]]*)\])?
        \s*(?P<spec>(?:[<>=!~]=?|===)\s*[^#;]*)?
        \s*$""",
    re.VERBOSE,
)


@dataclasses.dataclass(frozen=True)
class Requirement:
    name: str
    spec: str | None
    extras: tuple[str, ...] = ()
    marker: str | None = None
    url: str | None = None

    @property
    def normalized_name(self) -> str:
        return re.sub(r"[-_.]+", "-", self.name).lower()

    def specifier(self) -> str:
        """The version specifier in the spelling Piper's resolver expects."""
        if self.spec:
            return re.sub(r"\s+", "", self.spec)
        if self.extras:
            return ""
        return ""

    def __str__(self) -> str:
        text = self.name
        if self.extras:
            text += f"[{','.join(self.extras)}]"
        spec = self.specifier()
        return f"{text}{spec}" if spec else text


def marker_applies(marker: str | None) -> bool:
    """Evaluate a PEP 508 environment marker against the running interpreter.

    A marker that cannot be evaluated is treated as inapplicable so the build
    fails on a missing package rather than installing something the manifest
    excluded.
    """
    if not marker:
        return True
    try:
        from packaging.markers import Marker
        return bool(Marker(marker).evaluate())
    except Exception:
        return False


def parse_requirements(path: Path, *, skip_inapplicable: bool = True) -> list[Requirement]:
    """Parse a requirements.txt-style file.

    Comments, blank lines, -r includes and inline options are handled; a
    requirement whose specifier is a bare URL is recorded as a direct source.
    """
    if not path.is_file():
        raise PiperError(f"requirements file not found: {path}")
    parsed: list[Requirement] = []
    seen: set[str] = set()
    for number, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.split(" #", 1)[0].strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("-"):
            # -r/--requirement recursion and -e/--editable are out of scope.
            if line.startswith(("-r ", "--requirement ")):
                nested = path.parent / line.split(maxsplit=1)[1]
                parsed.extend(parse_requirements(nested))
            continue
        # Split the environment marker off before parsing the requirement; a
        # marker such as `; python_version >= "3.8"` must never be mistaken for
        # a package name.
        marker = None
        requirement_text = line
        if ";" in line:
            requirement_text, _, marker = line.partition(";")
            requirement_text = requirement_text.strip()
            marker = marker.strip()

        if requirement_text.startswith(("http://", "https://", "git+", "file://")):
            name = Path(requirement_text.split("#", 1)[0].split("@")[0]).name
            requirement = Requirement(name=name, spec=None, url=requirement_text, marker=marker)
        elif " @ " in requirement_text:
            # PEP 508 direct reference: "Name @ https://host/pkg.tar.gz"
            name, _, url = requirement_text.partition(" @ ")
            direct = _REQUIREMENT.match(name)
            if not direct:
                raise PiperError(f"{path}:{number}: cannot parse requirement: {raw.strip()!r}")
            extras = tuple(e.strip() for e in (direct["extras"] or "").split(",") if e.strip())
            requirement = Requirement(name=direct["name"], spec=None, extras=extras,
                                      marker=marker, url=url.strip())
        else:
            match = _REQUIREMENT.match(requirement_text)
            if not match:
                raise PiperError(f"{path}:{number}: cannot parse requirement: {raw.strip()!r}")
            extras = tuple(e.strip() for e in (match["extras"] or "").split(",") if e.strip())
            requirement = Requirement(name=match["name"], spec=match["spec"],
                                      extras=extras, marker=marker)
        if requirement.normalized_name in seen:
            continue
        seen.add(requirement.normalized_name)
        if skip_inapplicable and not marker_applies(requirement.marker):
            continue
        parsed.append(requirement)
    return parsed


# ── Piper CLI location ───────────────────────────────────────────────

def piper_command(python: str | None = None) -> list[str]:
    """argv prefix that runs Piper.

    Prefers the DOMBuild `piper` command so the installed plugin is used, and
    falls back to the in-tree module when running from a source tree.
    """
    executable = shutil_which("dombuild")
    if executable:
        return [executable, "piper"]
    module_root = Path(__file__).resolve().parent.parent / "stdlib"
    if (module_root / "piper" / "__init__.py").is_file():
        return [python or sys.executable, "-m", "piper"]
    raise PiperError("Piper is not installed; build DOMBuild or set PYTHONPATH to dombuild/stdlib")


def shutil_which(name: str) -> str | None:
    import shutil
    return shutil.which(name)


# ── Plan ─────────────────────────────────────────────────────────────

def plan(recipe: dict[str, Any], *, name: str, source_root: Path, build_dir: Path,
         output: Path, settings: dict[str, str], readonly: list[Path],
         requirements_root: Path | None = None) -> native.Dag:
    """Build the Piper DAG for one recipe. Pure function of its inputs."""
    requirements = recipe.get("requirements", ["requirements.txt"])
    base = requirements_root or source_root
    resolved: list[Requirement] = []
    for entry in requirements:
        candidate = Path(entry)
        resolved.extend(parse_requirements(candidate if candidate.is_absolute()
                                           else base / candidate))

    if not resolved:
        raise PiperError(f"{name}: no requirements to install")

    work = output / "work"
    prefix = recipe.get("prefix", "site")
    target = (source_root / prefix) if not Path(prefix).is_absolute() else Path(prefix)

    dag = native.Dag()
    readonly_str = [str(p) for p in readonly]

    dag.add(native.Node(
        id="scan",
        kind="scan",
        label=f"resolve {len(resolved)} requirement(s)",
        inputs=[str((base / entry) if not Path(entry).is_absolute() else entry)
                for entry in requirements],
        outputs=[str(work / "requirements.json"), str(work / "units.txt")],
        cwd=str(work),
    ))

    argv = piper_command()
    dag.add(native.Node(
        id="install",
        kind="install",
        label="piper install",
        inputs=["scan"],
        argv=argv + ["install", "-r", str(work / "requirements.json"),
                     "--target", str(target),
                     "--index-url", recipe.get("index_url",
                                               settings.get("index_url", "https://pypi.org/simple"))],
        cwd=str(source_root),
        outputs=[str(target / ".piper-installed.json")],
        readonly=readonly_str,
        writable=[str(work), str(target)],
        toolchain=argv[0],
    ))

    dag.add(native.Node(
        id="verify",
        kind="verify",
        label="verify imports",
        inputs=["install"],
        argv=[sys.executable, str(Path(__file__).with_name("piper_verify.py")),
              "--target", str(target),
              *[r.name.replace("-", "_") for r in resolved]],
        cwd=str(source_root),
        outputs=[str(work / "verified.json")],
        readonly=readonly_str,
        writable=[str(work)],
    ))
    return dag


# ── Execution ────────────────────────────────────────────────────────

def build(recipe: dict[str, Any], *, name: str, source_root: Path, build_dir: Path,
          store: Path, settings: dict[str, str], jobs: int, readonly: list[Path],
          verbose: bool, hermetic: bool, dry_run: bool,
          requirements_root: Path | None = None) -> dict[str, Any]:
    output = build_dir / settings.get("preset", "default") / name
    work = output / "work"
    if not dry_run:
        work.mkdir(parents=True, exist_ok=True)
        output.mkdir(parents=True, exist_ok=True)

    # Materialise the resolved requirement set before planning so the scan node
    # has a real file to hash and the DAG stays a pure function of its inputs.
    base = requirements_root or source_root
    if not dry_run:
        recipe_requirements = recipe.get("requirements", ["requirements.txt"])
        merged: list[Requirement] = []
        for entry in recipe_requirements:
            candidate = Path(entry)
            merged.extend(parse_requirements(candidate if candidate.is_absolute()
                                            else base / candidate))
        (work / "requirements.json").write_text(
            "\n".join(str(r) for r in merged) + "\n", encoding="utf-8")
        (work / "units.txt").write_text(f"{len(merged)} requirements\n", encoding="utf-8")

    dag = plan(recipe, name=name, source_root=source_root, build_dir=build_dir,
               output=output, settings=settings, readonly=readonly,
               requirements_root=base)
    executor = native.Executor(store=store, jobs=jobs, verbose=verbose,
                               hermetic=hermetic, dry_run=dry_run)
    outcome = executor.run(dag)

    if not dry_run:
        (output / "result.json").write_text(json.dumps({
            "version": 1, "package": name, "backend": "piper",
            "installer": piper_command()[0],
            "nodes": len(dag.nodes), "edges": len(dag.edges),
            "executed": outcome["executed"], "cached": outcome["cached"],
            "graph": dag.to_dict(),
        }, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    return {"output": output, "graph": dag.to_dict(),
            "executed": outcome["executed"], "cached": outcome["cached"]}
