#!/usr/bin/env python3
"""DOMBuild native hermetic build system.

Builds a dependency DAG directly from recipes without delegating to CMake,
Ninja or Make. Each node is content-addressed, cached in the package pool,
and executed inside a sandbox with a fixed environment.

Pipeline per recipe:

    scan -> compile -> archive -> link

`scan`   expands globs into a stable, sorted translation-unit list.
`compile` maps one translation unit to one object file.
`archive` collects objects into a static library (ar).
`link`    produces an executable or shared object from objects/libraries.

Nodes whose input hash already exists in the pool are not re-executed, which
makes rebuilds incremental and reproducible.
"""
from __future__ import annotations

import concurrent.futures
import dataclasses
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Any, Iterable

# A fixed environment makes every action reproducible regardless of the caller's
# locale, timezone, HOME or umask.
HERMETIC_ENV = {
    "LC_ALL": "C",
    "LANG": "C",
    "TZ": "UTC",
    "SOURCE_DATE_EPOCH": "0",
    "PYTHONHASHSEED": "0",
    "PYTHONDONTWRITEBYTECODE": "1",
}

# Directories never scanned for translation units.
EXCLUDED_DIRS = {
    ".git", ".hg", ".svn", "__pycache__", "node_modules", "third_party",
    "build", "env", ".venv", "venv", ".cache", ".mypy_cache", ".pytest_cache",
}


class NativeBuildError(Exception):
    pass


# ── Toolchain discovery ──────────────────────────────────────────────

def _find(*names: str) -> str | None:
    for name in names:
        found = shutil.which(name)
        if found:
            return found
    return None


@dataclasses.dataclass(frozen=True)
class Toolchain:
    cc: str
    cxx: str
    ar: str
    ranlib: str | None
    strip: str | None

    @classmethod
    def detect(cls, overrides: dict[str, str] | None = None) -> "Toolchain":
        overrides = overrides or {}
        cc = overrides.get("cc") or _find("cc", "gcc", "clang")
        cxx = overrides.get("cxx") or _find("c++", "g++", "clang++")
        ar = overrides.get("ar") or _find("ar", "llvm-ar")
        if not cc or not cxx or not ar:
            raise NativeBuildError(
                "native backend needs a C/C++ toolchain; install one or use the cmake backend")
        return cls(cc=cc, cxx=cxx, ar=ar,
                   ranlib=_find("ranlib", "llvm-ranlib"),
                   strip=overrides.get("strip") or _find("strip", "llvm-strip"))

    @property
    def compiler_kind(self) -> str:
        return "clang" if "clang" in self.cc else "gcc"

    def for_language(self, language: str) -> str:
        return self.cxx if language in {"c++", "cpp", "cxx", "cc"} else self.cc


# ── Source scanning ──────────────────────────────────────────────────

_SOURCE_SUFFIX = {
    ".c": "c",
    ".cc": "c++", ".cpp": "c++", ".cxx": "c++", ".c++": "c++",
    ".m": "c", ".mm": "c++",
    ".s": "asm", ".S": "asm",
}


# A scan that returns more units than this is almost always a recipe pointing at
# a whole monorepo rather than one package; fail loudly instead of emitting a
# graph with tens of thousands of nodes.
MAX_UNITS = 20000


def scan_sources(roots: Iterable[Path], patterns: Iterable[str] | None = None) -> list[Path]:
    """Expand source roots into a stable, sorted translation-unit list.

    Traversal prunes excluded directories in place. Filtering after rglob is
    equivalent for correctness but orders of magnitude slower: a monorepo scan
    would otherwise descend into third_party on every recipe.
    """
    suffixes = set(_SOURCE_SUFFIX) if not patterns else {p if p.startswith(".") else f".{p}"
                                                          for p in patterns}
    found: set[Path] = set()
    for root in roots:
        if root.is_file():
            if root.suffix in suffixes:
                found.add(root.resolve())
            continue
        if not root.is_dir():
            continue
        root = root.resolve()
        for directory, subdirectories, filenames in os.walk(root, topdown=True):
            # Prune in place so excluded subtrees are never entered.
            subdirectories[:] = [d for d in subdirectories if d not in EXCLUDED_DIRS]
            for name in filenames:
                if Path(name).suffix not in suffixes:
                    continue
                candidate = Path(directory) / name
                if candidate.is_file() or candidate.is_symlink():
                    found.add(candidate)
            if len(found) > MAX_UNITS:
                raise NativeBuildError(
                    f"scan of {root} found more than {MAX_UNITS} translation units; "
                    "narrow 'source_root' or restrict 'source_patterns'")
    return sorted(found, key=lambda p: str(p))


# ── DAG model ────────────────────────────────────────────────────────

@dataclasses.dataclass
class Node:
    id: str
    kind: str                      # scan | compile | archive | link | install
    label: str
    inputs: list[str]              # node ids and/or file paths
    argv: list[str] = dataclasses.field(default_factory=list)
    cwd: str = ""
    outputs: list[str] = dataclasses.field(default_factory=list)
    env: dict[str, str] = dataclasses.field(default_factory=dict)
    readonly: list[str] = dataclasses.field(default_factory=list)
    writable: list[str] = dataclasses.field(default_factory=list)
    toolchain: str = ""

    def to_dict(self) -> dict[str, Any]:
        return {
            "id": self.id,
            "kind": self.kind,
            "label": self.label,
            "inputs": list(self.inputs),
            "argv": list(self.argv),
            "cwd": self.cwd,
            "outputs": list(self.outputs),
            "env": dict(self.env),
            "readonly": list(self.readonly),
            "writable": list(self.writable),
            "toolchain": self.toolchain,
        }


@dataclasses.dataclass
class Edge:
    source: str
    target: str
    kind: str = "depends"           # depends | produces

    def to_dict(self) -> dict[str, Any]:
        return {"source": self.source, "target": self.target, "kind": self.kind}


class Dag:
    """Minimal typed build DAG."""

    def __init__(self) -> None:
        self.nodes: dict[str, Node] = {}
        self.edges: list[Edge] = []
        self._order: list[str] = []
        # Output path -> producing node id. Lets a consumer declare its inputs
        # as file paths while the graph still records a real dependency edge.
        self._producer: dict[str, str] = {}

    def add(self, node: Node) -> str:
        if node.id in self.nodes:
            raise NativeBuildError(f"duplicate node id: {node.id}")
        self.nodes[node.id] = node
        self._order.append(node.id)
        for output in node.outputs:
            self._producer[str(output)] = node.id
        for dep in node.inputs:
            # A path produced by another node becomes a graph edge; a plain
            # source file stays a file-level input only.
            source = self._producer.get(dep)
            self.edges.append(Edge(source if source is not None else dep, node.id))
        return node.id

    def roots(self) -> list[str]:
        targeted = {edge.target for edge in self.edges if edge.target in self.nodes}
        return [n for n in self._order if n not in targeted]

    def _indegree(self) -> tuple[dict[str, int], dict[str, list[str]]]:
        indegree = {n: 0 for n in self._order}
        successors: dict[str, list[str]] = {n: [] for n in self._order}
        for edge in self.edges:
            if edge.source in indegree and edge.target in indegree:
                indegree[edge.target] += 1
                successors[edge.source].append(edge.target)
        return indegree, successors

    def topo_order(self) -> list[str]:
        indegree, successors = self._indegree()
        remaining = dict(indegree)
        emitted: set[str] = set()
        order: list[str] = []
        while len(emitted) < len(self._order):
            ready = [n for n in self._order if remaining[n] == 0 and n not in emitted]
            if not ready:
                cyclic = sorted(set(self._order) - emitted)
                raise NativeBuildError(f"cyclic build graph: {', '.join(cyclic)}")
            for node in ready:
                emitted.add(node)
                order.append(node)
                for nxt in successors[node]:
                    remaining[nxt] -= 1
        return order

    def levels(self) -> list[list[str]]:
        """Topological levels: every node in a level may run concurrently."""
        _, successors = self._indegree()
        indegree = {n: 0 for n in self._order}
        for edge in self.edges:
            if edge.source in indegree and edge.target in indegree:
                indegree[edge.target] += 1
        remaining = dict(indegree)
        emitted: set[str] = set()
        levels: list[list[str]] = []
        while len(emitted) < len(self._order):
            ready = [n for n in self._order if remaining[n] == 0 and n not in emitted]
            if not ready:
                cyclic = sorted(set(self._order) - emitted)
                raise NativeBuildError(f"cyclic build graph: {', '.join(cyclic)}")
            levels.append(ready)
            emitted.update(ready)
            for node in ready:
                for nxt in successors[node]:
                    remaining[nxt] -= 1
        return levels

    def to_dict(self) -> dict[str, Any]:
        return {
            "version": 1,
            "nodes": [self.nodes[n].to_dict() for n in self._order],
            "edges": [e.to_dict() for e in self.edges if e.source in self.nodes],
            "roots": self.roots(),
        }


# ── Plan construction ────────────────────────────────────────────────

def _slug(text: str) -> str:
    return re.sub(r"[^A-Za-z0-9_.-]+", "_", text).strip("_") or "node"


def _object_name(source: Path, root: Path) -> str:
    relative = source.relative_to(root) if source.is_relative_to(root) else Path(source.name)
    return str(relative.with_suffix(".o")).replace(os.sep, "+")


def resolve_libraries(entries: Iterable[str], output: Path, root: Path) -> list[str]:
    """Resolve library arguments to absolute paths.

    Entries that look like linker flags ("-lm") pass through untouched. A
    relative path is looked up against several plausible bases and the first
    existing one wins, so both "<dep>/libfoo.a" (relative to <build>/<preset>)
    and a "build/<preset>/<dep>/" spelling resolve instead of doubling a prefix.
    """
    artifact_root = output.parent.parent                 # <build>/<preset>
    bases = [artifact_root, root, artifact_root.parent, artifact_root.parent.parent]
    resolved: list[str] = []
    for entry in entries:
        if entry.startswith("-"):
            resolved.append(entry)
            continue
        candidate = Path(entry)
        if candidate.is_absolute():
            resolved.append(str(candidate))
            continue
        match = next((b / candidate for b in bases if (b / candidate).exists()), None)
        resolved.append(str(match.resolve()) if match else str(artifact_root / candidate))
    return resolved


@dataclasses.dataclass
class NativePlan:
    dag: Dag
    work: Path
    artifacts: list[Path]
    object_dir: Path


def plan_recipe(recipe: dict[str, Any], *, name: str, root: Path, work: Path,
                output: Path, toolchain: Toolchain, settings: dict[str, Any],
                readonly: list[Path]) -> NativePlan:
    """Build the DAG for one recipe. Pure function of its inputs."""
    language = recipe.get("language", "c").lower()
    compiler = toolchain.for_language(language)
    is_cxx = language in {"c++", "cpp", "cxx", "cc"}

    sources = scan_sources([root], recipe.get("source_patterns"))
    if not sources:
        raise NativeBuildError(f"{name}: native backend found no sources under {root}")

    object_dir = work / "obj"
    build_type = settings.get("build_type", "Release")
    opt = {"Debug": "-O0", "Release": "-O2", "RelWithDebInfo": "-O2 -g",
           "MinSizeRel": "-Os"}.get(build_type, "-O2")
    std = recipe.get("cxx_standard") if is_cxx else recipe.get("c_standard")
    std_flag = f"-std={std}" if std else ("-std=gnu++17" if is_cxx else None)

    common_flags = [
        opt,
        "-fPIC",
        "-pipe",
        "-U_FORTIFY_SOURCE",
        "-fstack-protector-strong",
        "-fno-strict-aliasing",
        "-ffile-prefix-map=" + str(root) + "=.",
        "-Wl,--build-id=none",
        "--param=ssp-buffer-size=4",
    ]
    common_flags += recipe.get("cflags", [])
    for define in sorted(recipe.get("defines", {})):
        common_flags.append(f"-D{define}")
    # Actions run with cwd=<build>/work, so recipe-relative include paths must be
    # resolved against the source root before they reach the compiler.
    for include in recipe.get("include_dirs", []):
        candidate = Path(include)
        common_flags.append(f"-I{candidate if candidate.is_absolute() else (root / candidate)}")

    readonly_str = [str(p) for p in readonly]
    dag = Dag()

    # scan node: materialises the translation-unit set as a declared input.
    unit_list = work / "units.txt"
    scan = Node(
        id="scan",
        kind="scan",
        label=f"scan {len(sources)} translation units",
        inputs=[str(root)],
        outputs=[str(unit_list)],
        cwd=str(work),
        toolchain=compiler,
    )
    dag.add(scan)

    artifacts: list[Path] = []

    for source in sources:
        obj = object_dir / _object_name(source, root)
        argv = [compiler, *common_flags]
        if std_flag:
            argv.append(std_flag)
        if source.suffix in {".s", ".S"}:
            argv = [compiler, "-c"]
        argv += ["-MD", "-MF", str(obj) + ".d", "-c", str(source), "-o", str(obj)]
        unit_id = f"compile:{_slug(str(source.relative_to(root)))}"
        dag.add(Node(
            id=unit_id,
            kind="compile",
            label=f"cc {source.relative_to(root)}",
            inputs=["scan", str(source)],
            argv=argv,
            cwd=str(work),
            outputs=[str(obj)],
            readonly=readonly_str,
            writable=[str(work)],
            toolchain=compiler,
        ))

    objects = [str(object_dir / _object_name(s, root)) for s in sources]
    link_kind = recipe.get("link", "static")
    link_inputs = objects + [str(p) for p in readonly]

    if link_kind == "static":
        artifact = output / f"lib{name}.a"
        # 'D' makes the archive deterministic (zeroed timestamps, uid, mode).
        argv = [toolchain.ar, "rcsD", str(artifact), *objects]
        dag.add(Node(
            id="archive", kind="archive", label=f"ar lib{name}.a",
            inputs=objects, argv=argv, cwd=str(work),
            outputs=[str(artifact)], writable=[str(work), str(output)],
            toolchain=toolchain.ar,
        ))
    elif link_kind in {"shared", "so"}:
        artifact = output / f"lib{name}.so"
        soname = recipe.get("soname", f"lib{name}.so.1")
        argv = [compiler, "-shared", "-Wl,-soname," + soname, "-o", str(artifact), *objects]
        dag.add(Node(
            id="link", kind="link", label=f"link {soname}",
            inputs=objects + [str(p) for p in readonly], argv=argv, cwd=str(work),
            outputs=[str(artifact)], writable=[str(work), str(output)],
            toolchain=compiler,
        ))
    elif link_kind == "executable":
        artifact = output / name
        argv = [compiler, *recipe.get("ldflags", []), "-o", str(artifact), *objects,
                *resolve_libraries(recipe.get("libraries", []), output, root)]
        dag.add(Node(
            id="link", kind="link", label=f"link {name}",
            inputs=link_inputs, argv=argv, cwd=str(work),
            outputs=[str(artifact)], writable=[str(work), str(output)],
            toolchain=compiler,
        ))
    else:
        raise NativeBuildError(f"{name}: unsupported link kind {link_kind!r}; "
                               "use static, shared or executable")

    artifacts.append(artifact)
    return NativePlan(dag=dag, work=work, artifacts=artifacts, object_dir=object_dir)


# ── Content-addressed execution ──────────────────────────────────────

def file_digest(path: Path) -> str:
    digest = hashlib.sha256()
    if path.is_symlink():
        digest.update(b"link" + os.readlink(path).encode())
    elif path.is_file():
        stat = path.stat()
        digest.update(f"file:{stat.st_size}".encode())
        with open(path, "rb") as stream:
            for chunk in iter(lambda: stream.read(1 << 20), b""):
                digest.update(chunk)
    elif path.is_dir():
        digest.update(b"dir")
    else:
        digest.update(b"missing")
    return digest.hexdigest()


def tree_digest(root: Path) -> str:
    digest = hashlib.sha256()
    for path in sorted(root.rglob("*")):
        if EXCLUDED_DIRS.intersection(path.parts):
            continue
        relative = str(path.relative_to(root))
        for field in (relative.encode(), file_digest(path).encode()):
            digest.update(len(field).to_bytes(8, "big"))
            digest.update(field)
    return digest.hexdigest()


def node_identity(node: Node, roots: list[Path]) -> str:
    """Hash every declared input so cached nodes stay valid."""
    digest = hashlib.sha256()
    recipe = [node.kind, node.label, *node.argv, node.cwd,
              *map(str, roots), json.dumps(node.env, sort_keys=True)]
    for field in recipe:
        data = field.encode()
        digest.update(len(data).to_bytes(8, "big"))
        digest.update(data)
    for item in sorted(node.inputs):
        if item in {n for n in [] }:      # dependency ids are not file inputs
            continue
        candidate = Path(item)
        value = file_digest(candidate) if candidate.exists() else "node"
        digest.update(item.encode())
        digest.update(b"\0")
        digest.update(value.encode())
    return digest.hexdigest()


def sandbox(argv: list[str], cwd: Path, writable: list[Path], readonly: list[Path],
            environment: dict[str, str], *, backend: str = "bwrap") -> list[str]:
    """Wrap an action in a sandbox. Returns the argv to execute."""
    if shutil.which("bwrap") is None:
        return list(map(str, argv))
    command = ["bwrap", "--die-with-parent", "--unshare-all", "--new-session", "--clearenv"]
    for path in ("/usr", "/bin", "/sbin", "/lib", "/lib64", "/etc"):
        if Path(path).exists():
            command += ["--ro-bind", path, path]
    command += ["--proc", "/proc", "--dev", "/dev", "--tmpfs", "/tmp"]
    for path in readonly:
        command += ["--ro-bind", str(path), str(path)]
    for path in writable:
        command += ["--bind", str(path), str(path)]
    for key, value in environment.items():
        command += ["--setenv", key, value]
    command += ["--chdir", str(cwd), "--"] + list(map(str, argv))
    return command


class Executor:
    """Runs a Dag with caching, parallelism and an optional sandbox."""

    def __init__(self, *, store: Path, jobs: int = 1, verbose: bool = False,
                 hermetic: bool = True, dry_run: bool = False):
        self.store = store / "objects"
        self.jobs = max(1, jobs)
        self.verbose = verbose
        self.hermetic = hermetic
        self.dry_run = dry_run
        self.executed: list[str] = []
        self.cached: list[str] = []

    def log(self, message: str) -> None:
        if self.verbose:
            print(message, file=sys.stderr, flush=True)

    def run(self, dag: Dag) -> dict[str, Any]:
        order = dag.topo_order()
        state: dict[str, str] = {}   # node id -> "cached" | "executed"

        for level in dag.levels():
            batch = [dag.nodes[n] for n in level if dag.nodes[n].kind != "scan"]
            if not batch:
                continue
            self._run_batch(batch)
            for node in batch:
                state[node.id] = "executed"

        for node_id in order:
            node = dag.nodes[node_id]
            if node.kind == "scan":
                self._materialize_scan(node)
                state[node_id] = "executed"

        return {"executed": list(self.executed), "cached": list(self.cached),
                "nodes": state, "order": order}

    def _materialize_scan(self, node: Node) -> None:
        if self.dry_run:
            print(f"[dry-run] scan: {node.label}")
            return
        for output in node.outputs:
            path = Path(output)
            path.parent.mkdir(parents=True, exist_ok=True)
            if not path.exists():
                path.write_text(f"{node.label}\n", encoding="utf-8")

    def _cache_dir(self, node: Node) -> Path:
        """Content-addressed store location for this node's outputs."""
        return self.store / node_identity(node, node.readonly)

    def _restore(self, node: Node, cache: Path) -> None:
        """Copy cached outputs back into the build tree."""
        for output in node.outputs:
            destination = Path(output)
            origin = cache / Path(output).name
            if origin.exists():
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(origin, destination)
            elif destination.exists():
                # Cache entry predates this output list; drop it and rebuild.
                shutil.rmtree(cache, ignore_errors=True)
                self.cached.remove(node.id)
                return
        self.cached.append(node.id)

    def _publish(self, node: Node) -> None:
        """Record a node's outputs in the content-addressed store."""
        if not node.outputs:
            return
        cache = self._cache_dir(node)
        produced = False
        for output in node.outputs:
            origin = Path(output)
            if origin.exists():
                cache.mkdir(parents=True, exist_ok=True)
                shutil.copy2(origin, cache / origin.name)
                produced = True
        if not produced:
            shutil.rmtree(cache, ignore_errors=True)

    def _run_batch(self, batch: list[Node]) -> None:
        pending: list[Node] = []
        for node in batch:
            cache = self._cache_dir(node)
            if node.outputs and cache.is_dir() and not self.dry_run:
                self._restore(node, cache)
                if node.id in self.cached:
                    self.log(f"  cached  {node.label}")
                continue
            pending.append(node)

        if not pending:
            return

        if self.dry_run:
            for node in pending:
                print(f"[dry-run] {node.kind}: {' '.join(map(str, node.argv))}")
                self.executed.append(node.id)
            return

        for node in pending:
            for directory in node.writable:
                Path(directory).mkdir(parents=True, exist_ok=True)
            for output in node.outputs:
                Path(output).parent.mkdir(parents=True, exist_ok=True)

        environment = dict(HERMETIC_ENV)
        environment.update(node.env)
        environment.setdefault("HOME", node.cwd)
        environment.setdefault("TMPDIR", "/tmp")

        if self.jobs == 1 or len(pending) == 1:
            for node in pending:
                self._execute(node, environment)
            return

        with concurrent.futures.ThreadPoolExecutor(max_workers=self.jobs) as pool:
            futures = {pool.submit(self._execute, node, environment): node
                       for node in pending}
            for future in concurrent.futures.as_completed(futures):
                future.result()

    def _execute(self, node: Node, environment: dict[str, str]) -> None:
        argv = list(map(str, node.argv))
        if not argv:
            raise NativeBuildError(f"{node.id}: empty action")
        if self.hermetic:
            argv = sandbox(argv, Path(node.cwd), [Path(p) for p in node.writable],
                           [Path(p) for p in node.readonly], environment)
        print("+ " + " ".join(argv), flush=True)
        completed = subprocess.run(argv, cwd=node.cwd, env={**os.environ, **environment})
        if completed.returncode != 0:
            raise NativeBuildError(f"{node.label}: action failed with status {completed.returncode}")
        self.executed.append(node.id)
        self._publish(node)


# ── Public entry point ───────────────────────────────────────────────

def build(recipe: dict[str, Any], *, name: str, source_root: Path, build_dir: Path,
          store: Path, settings: dict[str, str], jobs: int, readonly: list[Path],
          verbose: bool, hermetic: bool, dry_run: bool,
          toolchain: Toolchain | None = None) -> dict[str, Any]:
    """Plan and execute one native recipe. Returns a result record."""
    output = build_dir / settings.get("preset", "default") / name
    work = output / "work"
    if not dry_run:
        work.mkdir(parents=True, exist_ok=True)
        output.mkdir(parents=True, exist_ok=True)

    chain = toolchain or Toolchain.detect(settings.get("cache", {}).get("toolchain"))
    plan = plan_recipe(recipe, name=name, root=source_root, work=work, output=output,
                       toolchain=chain, settings=settings, readonly=readonly)
    executor = Executor(store=store, jobs=jobs, verbose=verbose, hermetic=hermetic, dry_run=dry_run)
    outcome = executor.run(plan.dag)

    if not dry_run:
        result = {
            "version": 1,
            "package": name,
            "backend": "native",
            "language": recipe.get("language", "c"),
            "link": recipe.get("link", "static"),
            "toolchain": {"cc": chain.cc, "cxx": chain.cxx, "ar": chain.ar,
                          "kind": chain.compiler_kind},
            "artifacts": [str(p.relative_to(output)) for p in plan.artifacts],
            "nodes": len(plan.dag.nodes),
            "edges": len(plan.dag.edges),
            "executed": outcome["executed"],
            "cached": outcome["cached"],
            "digest": tree_digest(output),
            "graph": plan.dag.to_dict(),
        }
        (output / "result.json").write_text(json.dumps(result, indent=2, sort_keys=True) + "\n",
                                            encoding="utf-8")
    return {"output": output, "artifacts": plan.artifacts, "graph": plan.dag.to_dict(),
            "executed": outcome["executed"], "cached": outcome["cached"]}


def graph(recipe: dict[str, Any], *, name: str, source_root: Path, build_dir: Path,
          settings: dict[str, str], toolchain: Toolchain | None = None) -> Dag:
    """Build the DAG without executing it."""
    output = build_dir / settings.get("preset", "default") / name
    work = output / "work"
    chain = toolchain or Toolchain.detect(settings.get("cache", {}).get("toolchain"))
    return plan_recipe(recipe, name=name, root=source_root, work=work, output=output,
                       toolchain=chain, settings=settings, readonly=[]).dag
