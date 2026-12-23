#!/usr/bin/env python3
"""DOMBuild composed-project driver (stdlib only).

JSON DOMBuildFiles describe package recipes; Beeld remains the native action IR.
Acquisition is a separate phase and all paths are relative to their declaring file.
"""
import argparse
try:
    import fcntl
except ImportError:  # Windows has no POSIX file locking; pool writes run unlocked.
    fcntl = None
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import shlex
import subprocess
import sys
import tempfile

# Interpreter spelling for byte-compilation recipes. POSIX systems provide
# `python3`; native Windows typically only provides `python`, so fall back to
# the running interpreter there. Linux output is unchanged.
PYTHON3 = "python3" if shutil.which("python3") else sys.executable

# The native DAG backend and the graph exporters ship beside this driver so an
# installed DOMBuild keeps its own build system rather than reaching for CMake.
sys.path.insert(0, str(Path(__file__).resolve().parent))

import dombuild_graph
import dombuild_native
import dombuild_piper
import dombuild_git

# Kinds handled by the built-in native DAG backend. Anything else (cmake, go,
# cargo, python, command, sources) keeps its existing dedicated implementation.
NATIVE_KINDS = {"native", "hermetic"}


class BuildError(Exception):
    pass


def read_json(path):
    try:
        value = json.loads(Path(path).read_text())
    except (OSError, ValueError) as exc:
        raise BuildError(f"{path}: {exc}") from exc
    if not isinstance(value, dict) or value.get("version") != 1:
        raise BuildError(f"{path}: expected a version 1 object")
    return value


def atomic_json(path, value):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(dir=path.parent)
    try:
        with os.fdopen(fd, "w") as stream:
            json.dump(value, stream, indent=2, sort_keys=True)
            stream.write("\n")
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def run(argv, **kwargs):
    print("+ " + " ".join(map(str, argv)), flush=True)
    subprocess.run(list(map(str, argv)), check=True, **kwargs)


def safe_name(name):
    if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9_.+-]+", name):
        raise BuildError(f"invalid package name: {name!r}")
    return name


def contained(root, path):
    result = (root / path).resolve()
    if not result.is_relative_to(root.resolve()):
        raise BuildError(f"path escapes source root: {path}")
    return result


class Composition:
    def __init__(self, path):
        self.path = Path(path).resolve()
        self.manifest = read_json(self.path)
        self.recipes = {}
        self.packages = {}
        self.package_stack = set()
        self.settings = {}
        self.load(self.path, [])

    def package_file(self, path):
        path = path.resolve()
        if path in self.package_stack:
            raise BuildError(f"cyclic package include: {path}")
        self.package_stack.add(path)
        try:
            value = read_json(path)
            for include in value.get("include", []):
                self.package_file(path.parent / include)
            for name, package in value.get("packages", {}).items():
                safe_name(name)
                package = dict(package)
                if name in self.packages and self.packages[name] != package:
                    raise BuildError(f"conflicting dependency: {name}")
                self.packages[name] = package
        finally:
            self.package_stack.remove(path)

    def load(self, path, stack, inherited=None):
        """Load one manifest and, transitively, everything it includes.

        `inherited` carries the settings accumulated along the include path, so
        a local DOMBuildFile transparently picks up the root manifest's options
        (prefix, backend, mirror, installer, ...) and may still override them
        with its own "settings" block.
        """
        path = path.resolve()
        if path in stack:
            raise BuildError(f"cyclic project include: {path}")
        value = read_json(path)
        settings = dict(inherited or {})
        declared = value.get("settings", {})
        if not isinstance(declared, dict):
            raise BuildError(f"{path}: 'settings' must be an object")
        settings.update(declared)
        if not inherited:
            self.settings = settings
        paired = path.parent / value.get("package_file", "DOMBuildPkg")
        if paired.exists():
            self.package_file(paired)
        elif "package_file" in value:
            raise BuildError(f"explicit package file missing: {paired}")
        for include in value.get("include", []):
            self.load(path.parent / include, stack + [path], settings)
        for name, recipe in value.get("build", {}).items():
            safe_name(name)
            if name in self.recipes:
                raise BuildError(f"duplicate build package: {name}")
            recipe = dict(recipe)
            recipe["source_root"] = str((path.parent / recipe.get("source_root", ".")).resolve())
            recipe["manifest"] = str(path)
            recipe["inherited"] = settings
            self.recipes[name] = recipe

    def settings_for(self, recipe):
        """Effective settings for one recipe: manifest chain plus its own block."""
        merged = dict(recipe.get("inherited") or self.settings)
        merged.update(recipe.get("settings") or {})
        return merged

    def select(self, names):
        ordered, visiting, visited = [], set(), set()

        def visit(name):
            if name in visiting:
                raise BuildError(f"cyclic build dependency: {name}")
            if name in visited:
                return
            if name not in self.recipes:
                raise BuildError(f"unknown build package: {name}")
            visiting.add(name)
            for dependency in self.recipes[name].get("dependencies", []):
                visit(dependency)
            visiting.remove(name)
            visited.add(name)
            ordered.append(name)

        for name in names:
            visit(name)
        return ordered


def preset(path, name):
    if not path.exists():
        if name != "default":
            raise BuildError(f"preset file missing: {path}")
        return {}
    values = read_json(path).get("presets", {})

    def resolve(key, stack):
        if key in stack:
            raise BuildError(f"cyclic preset inheritance: {key}")
        if key not in values:
            raise BuildError(f"unknown preset: {key}")
        result = {}
        def merge(value):
            for field, item in value.items():
                if field in {"cache", "environment"}:
                    result[field] = {**result.get(field, {}), **item}
                else:
                    result[field] = item
        parents = values[key].get("inherits", [])
        if isinstance(parents, str):
            parents = [parents]
        for parent in parents:
            merge(resolve(parent, stack + [key]))
        merge(values[key])
        return result

    return resolve(name, [])


def tree_digest(root):
    digest = hashlib.sha256()
    for path in sorted(root.rglob("*")):
        relative = path.relative_to(root)
        if ".git" in relative.parts:
            continue
        if path.is_symlink():
            data = os.readlink(path).encode()
            kind = b"link"
        elif path.is_file():
            data = path.read_bytes()
            kind = b"exec" if path.stat().st_mode & 0o111 else b"file"
        else:
            continue
        for field in (str(relative).encode(), kind, data):
            digest.update(len(field).to_bytes(8, "big"))
            digest.update(field)
    return digest.hexdigest()


class Acquisition:
    def __init__(self, composition, store, offline=False, vendor=False, dry_run=False, git_backend=None):
        self.composition = composition
        self.store = store
        self.offline = offline
        self.vendor = vendor
        self.dry_run = dry_run
        self.git_backend = git_backend or os.environ.get("DOMBUILD_GIT_BACKEND")
        self.lock_path = composition.path.parent / "DOMBuildPkg.lock"
        self.lock = read_json(self.lock_path) if self.lock_path.exists() else {"version": 1, "packages": {}}
        self.resolved = {}

    # Any https Git remote is acceptable (GitHub, GitLab, kernel.org, ...).
    # The https-only rule still rejects file://, ext:: and other transport
    # tricks that could execute local code during fetch.
    REMOTE_URL = r"https://[^\s'\"<>|;`$&*?~^\\]+"

    def remote_source(self, name, entry):
        """(url, revision, subdir) for a package, or None when it has no remote.

        The manifest entry wins; when it only declares a "local" path that has
        disappeared (a pruned third_party checkout), the URL recorded in the
        lock file is used so acquisition can recover by cloning.
        """
        url = entry.get("github", "")
        revision = entry.get("revision", "HEAD")
        subdir = entry.get("subdir", ".")
        if not url:
            locked = self.lock["packages"].get(name) or {}
            url = locked.get("github", "")
            revision = locked.get("revision", revision)
            subdir = locked.get("subdir", subdir)
        if not url:
            return None
        if not re.fullmatch(self.REMOTE_URL, url):
            raise BuildError(f"{name}: dependency needs an https:// Git source in DOMBuildPkg")
        return url, revision, subdir

    def materialize(self, name, source, destination):
        """Repopulate a declared destination whose local tree is missing.

        Never replaces an existing directory: a populated checkout always wins
        and only absent packages are cloned, which keeps acquisition idempotent
        and offline-friendly once third_party/ has been restored.
        """
        if destination.exists():
            return
        if self.dry_run:
            print(f"[dry-run] materialize {name}: {source} -> {destination}")
            return
        destination.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=destination.parent) as temporary:
            staging = Path(temporary) / "staging"
            shutil.copytree(source, staging, ignore=shutil.ignore_patterns(".git"), symlinks=True)
            os.replace(staging, destination)
        print(f"materialized {name} -> {destination}")

    def acquire(self, name, source_root):
        if name in self.resolved:
            return self.resolved[name]
        if name not in self.composition.packages:
            raise BuildError(f"dependency absent from DOMBuildPkg: {name}")
        entry = self.composition.packages[name]
        destination = entry.get("destination", f"third_party/{name}")
        local = contained(source_root, destination)
        if self.vendor:
            # Installer previews may plan to clone these directories first.
            # Actual vendor builds still require the populated source tree.
            if not local.is_dir() and not self.dry_run:
                raise BuildError(f"vendored dependency missing: {local}")
            if self.dry_run:
                print(f"[dry-run] use vendored {name}: {local}")
            self.resolved[name] = local
            return local
        if "local" not in entry and local.is_dir():
            print(f"use existing {name}: {local}")
            self.resolved[name] = local
            return local
        if "local" in entry:
            source = contained(source_root, entry["local"])
            if source == local and source.is_dir():
                print(f"use existing {name}: {local}")
                self.resolved[name] = local
                return local
            if source.is_dir():
                if self.dry_run:
                    print(f"[dry-run] use local {name}: {source}")
                    if local != source:
                        self.materialize(name, source, local)
                    self.resolved[name] = source
                    return source
                digest = tree_digest(source)
                record = {"version": 1, "local": entry["local"], "sha256": digest}
                locked = self.lock["packages"].get(name)
                if locked and locked.get("local") and locked != record:
                    raise BuildError(f"{name}: local source conflicts with lock; remove its lock entry to update")
                identity = hashlib.sha256((entry["local"] + "\n" + digest).encode()).hexdigest()
                cache = self.store / "sources" / identity
                if cache.is_dir():
                    if tree_digest(cache) != digest:
                        raise BuildError(f"{name}: cached source integrity failure")
                else:
                    cache.parent.mkdir(parents=True, exist_ok=True)
                    with tempfile.TemporaryDirectory(dir=cache.parent) as temporary:
                        publication = Path(temporary) / "publication"
                        shutil.copytree(source, publication, ignore=shutil.ignore_patterns(".git"), symlinks=True)
                        os.replace(publication, cache)
                self.lock["packages"][name] = record
                atomic_json(self.lock_path, self.lock)
                if local != source:
                    self.materialize(name, cache, local)
                self.resolved[name] = cache
                return cache
            # The local tree is gone (e.g. third_party/ was removed); fall
            # through to remote recovery instead of failing outright.
        remote = self.remote_source(name, entry)
        if remote is None:
            missing = contained(source_root, entry["local"]) if "local" in entry else local
            raise BuildError(f"{name}: local dependency missing and no GitHub fallback in DOMBuildPkg or lock: {missing}")
        url, revision, subdir = remote
        locked = self.lock["packages"].get(name)
        if locked and locked.get("github") and (locked["github"] != url or locked.get("revision", "HEAD") != revision or locked.get("subdir", ".") != subdir):
            raise BuildError(f"{name}: lock conflicts with DOMBuildPkg; remove its lock entry to update")
        identity = hashlib.sha256((url + "\n" + subdir + "\n" + (locked["commit"] if locked and locked.get("github") else revision)).encode()).hexdigest()
        cache = self.store / "sources" / identity
        marker = self.store / "sources" / (identity + ".json")
        if self.dry_run:
            print(f"[dry-run] acquire {name}: {url} @ {locked['commit'] if locked and locked.get('github') else revision} -> {cache}")
            self.materialize(name, cache, local)
            self.resolved[name] = cache
            return cache
        if marker.exists() and cache.is_dir():
            record = read_json(marker)
            actual = tree_digest(cache)
            if actual != record["sha256"] or (locked and locked.get("github") and actual != locked.get("sha256")):
                raise BuildError(f"{name}: cached source integrity failure")
        else:
            if self.offline:
                raise BuildError(f"{name}: offline source cache miss")
            cache.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(dir=cache.parent) as temporary:
                checkout = Path(temporary) / "checkout"
                selector = locked["commit"] if locked and locked.get("github") else revision
                if self.git_backend == "git":
                    run(["git", "init", "-q", checkout])
                    run(["git", "-C", checkout, "remote", "add", "origin", url])
                    run(["git", "-C", checkout, "fetch", "--depth", "1", "origin", selector])
                    run(["git", "-C", checkout, "checkout", "-q", "--detach", "FETCH_HEAD"])
                    commit = subprocess.check_output(["git", "-C", str(checkout), "rev-parse", "HEAD"], text=True).strip()
                    if (checkout / ".gitmodules").exists():
                        run(["git", "-C", checkout, "submodule", "update", "--init", "--recursive", "--depth", "1"])
                else:
                    commit = dombuild_git.fetch(url, selector, checkout, self.git_backend)
                payload = contained(checkout, subdir)
                if not payload.is_dir():
                    raise BuildError(f"{name}: missing upstream subdirectory {subdir}")
                record = {"version": 1, "github": url, "revision": revision, "commit": commit, "sha256": tree_digest(payload)}
                if subdir != ".":
                    record["subdir"] = subdir
                if locked and locked.get("github") and record != locked:
                    raise BuildError(f"{name}: acquired source conflicts with lock")
                publication = Path(temporary) / "publication"
                shutil.copytree(payload, publication, ignore=shutil.ignore_patterns(".git"), symlinks=True)
                if cache.exists():
                    shutil.rmtree(cache)
                os.replace(publication, cache)
                atomic_json(marker, record)
        self.lock["packages"][name] = record
        # Keep both the initial selector and immutable commit cache keys usable.
        pinned = hashlib.sha256((url + "\n" + subdir + "\n" + record["commit"]).encode()).hexdigest()
        pinned_path = cache.parent / pinned
        if pinned_path != cache and not pinned_path.exists():
            pinned_path.symlink_to(cache.name, target_is_directory=True)
            atomic_json(cache.parent / (pinned + ".json"), record)
        atomic_json(self.lock_path, self.lock)
        self.materialize(name, cache, local)
        self.resolved[name] = cache
        return cache


def sandbox(argv, cwd, writable, readonly, environment):
    if not shutil.which("bwrap"):
        raise BuildError("hermetic builds require bubblewrap")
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
    run(command)


# Backends the driver can drive. "native" is DOMBuild's own DAG engine and is
# the default; the others delegate to an external tool.
BACKENDS = ("native", "cmake", "ninja", "meson")

# Recipe kinds that keep their dedicated implementation. A recipe only reaches
# the native DAG backend when it declares one, or when it looks like ordinary
# compiled source and nothing has asked for another backend.
DEDICATED_KINDS = {"cmake", "ninja", "meson", "go", "cargo", "python",
                   "command", "sources", "piper"}

# Backends that wrap an existing build description rather than planning one.
GENERATED_BACKENDS = {"cmake", "ninja", "meson"}


def resolve_kind(recipe, settings, options):
    """Pick the build backend for a recipe.

    Precedence, highest first: the CLI --backend, then the selected preset, then
    the manifest settings inherited from the root DOMBuildFile, then the
    recipe's own "kind". Native is the default for ordinary compiled sources.
    External recipes without native source metadata retain their declared
    backend when the requested backend is native.
    """
    declared = recipe.get("kind")
    if declared in NATIVE_KINDS:
        declared = "native"
    forced = options.backend or settings.get("backend")
    if forced:
        if forced not in BACKENDS:
            raise BuildError(f"unknown backend {forced!r}; use one of {', '.join(BACKENDS)}")
        if (forced == "native" and declared in GENERATED_BACKENDS
                and not looks_like_compiled_sources(recipe)):
            return declared
        # An explicit backend still respects recipes that cannot be expressed as
        # a generated build (go, cargo, piper, literal commands).
        if declared and declared not in GENERATED_BACKENDS and declared not in NATIVE_KINDS:
            if declared in DEDICATED_KINDS:
                return declared
        if declared == "native" and not looks_like_compiled_sources(recipe):
            return "command"
        return forced
    if declared:
        return declared
    if not looks_like_compiled_sources(recipe):
        return "command"
    return "native"


def looks_like_compiled_sources(recipe):
    """True when a recipe describes compiled C/C++/asm sources.

    A recipe without "kind" that names sources, a language or include paths is
    treated as a native build target. Recipes that only supply "commands" keep
    the literal command recipe.
    """
    if recipe.get("commands"):
        return False
    return bool(recipe.get("sources") or recipe.get("language")
                or recipe.get("include_dirs") or recipe.get("defines")
                or recipe.get("link"))


def names_for(composition, targets, settings):
    """Ordered package selection shared by the build and graph commands."""
    names = targets or settings.get("targets") or composition.manifest.get("default", list(composition.recipes))
    if names == ["*"]:
        names = list(composition.recipes)
    return composition.select(names)


def build_graph(composition, options, settings, targets):
    """Assemble the repository-wide build DAG and return its serialisable form."""
    packages = []
    edges = []
    for package in names_for(composition, targets, settings):
        entry = composition.recipes[package]
        kind = resolve_kind(entry, settings, options)
        node = {"package": package, "kind": kind,
                "depends": list(entry.get("dependencies", [])),
                "requires": list(entry.get("requires", [])),
                "source_root": entry["source_root"],
                "manifest": entry["manifest"],
                "nodes": [], "edges": []}
        if kind in NATIVE_KINDS:
            # Match what the build does: it stages `source_inputs` and then works
            # inside `source`. Planning against the bare source_root would scan
            # the whole repository for a recipe that builds one subdirectory.
            entry_root = Path(entry["source_root"]) / entry.get("source", ".")
            try:
                dag = dombuild_native.graph(
                    entry, name=package, source_root=entry_root,
                    build_dir=options.build_dir, settings=settings)
                payload = dag.to_dict()
                node["nodes"] = payload["nodes"]
                node["edges"] = payload["edges"]
            except dombuild_native.NativeBuildError as error:
                node["error"] = str(error)
        packages.append(node)
        for dependency in entry.get("dependencies", []):
            edges.append({"source": dependency, "target": package, "kind": "depends"})
    return {"version": 1, "name": composition.manifest.get("name", "domweave"),
            "preset": options.preset, "packages": packages, "edges": edges}


def build_package(name, recipe, acquisition, options, settings):
    recipe_settings = dict(settings)
    recipe_settings.update(recipe.get("settings") or {})
    settings = recipe_settings
    source_root = Path(recipe["source_root"])
    mode = settings.get("hermetic", False)
    output = options.build_dir / options.preset / name
    if options.dry_run:
        print(f"[dry-run] package {name} ({recipe.get('kind', 'command')}) -> {output}")
    else:
        output.mkdir(parents=True, exist_ok=True)
    dependencies = {}
    overlays = {}
    for dependency in recipe.get("requires", []):
        dependencies[dependency] = acquisition.acquire(dependency, source_root)
    if recipe.get("kind") == "sources":
        if not options.dry_run:
            atomic_json(output / "result.json", {"version": 1, "package": name, "sources": {n: str(p) for n, p in dependencies.items()}})
        return
    # An immutable staging tree also prevents acquisition from replacing user work.
    # Project-local third_party adaptations are retained in --vendor mode only.
    root = source_root
    if not options.vendor:
        root = output / "source"
        excluded = {".git", "env", ".venv", "__pycache__", "node_modules", "third_party"}

        def ignore(directory, names):
            return [n for n in names if n in excluded or
                    ((n == "build" or n.startswith(("build-", "build_"))) and (Path(directory) / n).is_dir()) or
                    (Path(directory) / n).resolve() == options.build_dir]

        if root.exists() and not options.dry_run:
            shutil.rmtree(root)
        inputs = recipe.get("source_inputs", ["."])
        if not options.dry_run:
            root.mkdir()
        for relative in inputs:
            original = contained(source_root, relative)
            destination = contained(root, relative)
            if options.dry_run:
                if not original.exists():
                    raise BuildError(f"{name}: source input missing: {relative}")
                print(f"[dry-run] stage {original} -> {destination}")
            elif original.is_dir():
                shutil.copytree(original, destination, ignore=ignore, symlinks=True, dirs_exist_ok=True)
            elif original.is_file():
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(original, destination)
            else:
                raise BuildError(f"{name}: source input missing: {relative}")
        for target, relative in recipe.get("source_mappings", {}).items():
            original = contained(source_root, relative)
            adapted = contained(root, target)
            if options.dry_run:
                if not original.exists():
                    raise BuildError(f"{name}: source mapping missing: {relative}")
                print(f"[dry-run] map {original} -> {adapted}")
            elif original.is_dir():
                shutil.copytree(original, adapted, ignore=ignore, symlinks=True, dirs_exist_ok=True)
            else:
                adapted.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(original, adapted)
        for dependency, path in dependencies.items():
            destination = contained(root, acquisition.composition.packages[dependency].get("destination", f"third_party/{dependency}"))
            if options.dry_run:
                print(f"[dry-run] stage dependency {path} -> {destination}")
                for target, relative in acquisition.composition.packages[dependency].get("overlay", {}).items():
                    original = contained(source_root, relative)
                    adapted = contained(destination, target)
                    if not original.is_file():
                        raise BuildError(f"{name}: overlay missing: {relative}")
                    print(f"[dry-run] overlay {original} -> {adapted}")
                continue
            if destination.is_symlink():
                destination.unlink()
            elif destination.exists():
                shutil.rmtree(destination)
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copytree(path, destination, symlinks=True)
            for target, relative in acquisition.composition.packages[dependency].get("overlay", {}).items():
                original = contained(source_root, relative)
                adapted = contained(destination, target)
                adapted.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(original, adapted)
                overlays[relative] = hashlib.sha256(original.read_bytes()).hexdigest()
    work = output / "work"
    if not options.dry_run:
        work.mkdir(exist_ok=True)
    home = output / "home"
    if not options.dry_run:
        home.mkdir(exist_ok=True)
    environment = {"PATH": "/usr/local/bin:/usr/bin:/bin", "HOME": str(home), "TMPDIR": "/tmp", "LANG": "C.UTF-8", "LC_ALL": "C.UTF-8", "SOURCE_DATE_EPOCH": "0", "PYTHONPYCACHEPREFIX": str(work / "pycache"), "GOCACHE": str(work / "gocache"), "GOMODCACHE": str(work / "gomodcache"), "CARGO_HOME": str(work / "cargo-home")}
    readonly = [root]
    venv = options.venvfs or settings.get("venvfs")
    if venv:
        venv = Path(venv).resolve()
        if not (venv / "bin").is_dir():
            raise BuildError(f"VenvFS view needs a bin directory: {venv}")
        readonly.append(venv)
        environment["PATH"] = str(venv / "bin") + ":" + environment["PATH"]
        environment["VIRTUAL_ENV"] = str(venv)
    environment.update(recipe.get("environment", {}))
    environment.update(settings.get("environment", {}))
    kind = resolve_kind(recipe, settings, options)
    source = contained(root, recipe.get("source", "."))
    commands = []
    cwd = source
    if kind == "piper":
        # Install Python requirements with DOMBuild's own package installer.
        try:
            outcome = dombuild_piper.build(
                recipe, name=name, source_root=source, build_dir=options.build_dir,
                store=options.store, settings=settings, jobs=options.jobs,
                readonly=list(readonly), verbose=options.verbose,
                hermetic=mode or not options.no_hermetic, dry_run=options.dry_run,
                requirements_root=Path(recipe["source_root"]) / recipe.get("source", "."))
        except dombuild_piper.PiperError as error:
            raise BuildError(str(error)) from error
        if options.dry_run:
            return
        atomic_json(output / "result.json", {
            "version": 1, "package": name, "backend": "piper",
            "hermetic": bool(mode or not options.no_hermetic),
            "dependencies": {n: acquisition.lock["packages"].get(n, {"vendored": True})
                             for n in dependencies},
            "recipe": recipe,
            "nodes": len(outcome["graph"]["nodes"]),
            "executed": outcome["executed"], "cached": outcome["cached"],
        })
        return
    if kind in NATIVE_KINDS:
        # Built-in DAG execution: no CMake, no Ninja, no Make.
        # Dry-run prints staging operations but does not create the staging
        # tree. Discover translation units in the existing checkout instead.
        planning_source = contained(source_root, recipe.get("source", ".")) if options.dry_run else source
        readonly_paths = list(readonly)
        try:
            outcome = dombuild_native.build(
                recipe, name=name, source_root=planning_source, build_dir=options.build_dir,
                store=options.store, settings=settings, jobs=options.jobs,
                readonly=readonly_paths, verbose=options.verbose,
                hermetic=mode or not options.no_hermetic, dry_run=options.dry_run,
            )
        except dombuild_native.NativeBuildError as error:
            raise BuildError(str(error)) from error
        if options.dry_run:
            return
        dependencies_lock = {n: acquisition.lock["packages"].get(n, {"vendored": True})
                             for n in dependencies}
        atomic_json(output / "result.json", {
            "version": 1, "package": name, "backend": "native",
            "hermetic": bool(mode or not options.no_hermetic),
            "dependencies": dependencies_lock,
            "recipe": recipe,
            "artifacts": [str(p.relative_to(output)) for p in outcome["artifacts"]],
            "nodes": len(outcome["graph"]["nodes"]),
        })
        return
    if kind == "cmake":
        variables = dict(recipe.get("cache", {}))
        variables.setdefault("CMAKE_POLICY_VERSION_MINIMUM", "3.5")
        variables["CMAKE_BUILD_TYPE"] = settings.get("build_type", "Release")
        variables["FETCHCONTENT_FULLY_DISCONNECTED"] = mode or options.offline
        variables.update(settings.get("cache", {}))
        configure = ["cmake", "-S", source, "-B", work]
        for key, value in sorted(variables.items()):
            if isinstance(value, bool):
                value = "ON" if value else "OFF"
            configure.append(f"-D{key}={value}")
        commands = [configure, ["cmake", "--build", work, "--parallel", str(options.jobs)]]
        if recipe.get("targets"):
            commands[-1] += ["--target"] + recipe["targets"]
    elif kind == "ninja":
        # Meson drives CMake-style project descriptions but plans with Ninja.
        # Meson writes build.ninja, so the second command invokes Ninja directly.
        variables = dict(recipe.get("cache", {}))
        variables.setdefault("CMAKE_POLICY_VERSION_MINIMUM", "3.5")
        variables["CMAKE_BUILD_TYPE"] = settings.get("build_type", "Release")
        variables["FETCHCONTENT_FULLY_DISCONNECTED"] = mode or options.offline
        variables.update(settings.get("cache", {}))
        configure = ["meson", "setup", work, source]
        for key, value in sorted(variables.items()):
            configure.append(f"-D{key}={'true' if value is True else 'false' if value is False else value}")
        build = ["ninja", "-C", work]
        if recipe.get("targets"):
            build += recipe["targets"]
        build += ["-j", str(options.jobs)]
        commands = [configure, build]
    elif kind == "meson":
        variables = dict(recipe.get("cache", {}))
        variables["build_type"] = settings.get("build_type", "Release")
        variables.update(settings.get("cache", {}))
        configure = ["meson", "setup", work, source]
        for key, value in sorted(variables.items()):
            configure.append(f"-D{key}={'true' if value is True else 'false' if value is False else value}")
        build = ["meson", "compile", "-C", work]
        if recipe.get("targets"):
            build += recipe["targets"]
        commands = [configure, build]
    elif kind == "go":
        if options.offline or mode:
            environment["GOPROXY"] = "off"
            environment["GOSUMDB"] = "off"
        commands = [["go", "build", "-o", str(work) + "/", "./..."]]
    elif kind == "cargo":
        cargo = "cargo"
        # Resolve rustup's real compiler before dropping HOME/configuration.
        # The selected sysroot becomes a declared read-only toolchain input.
        if not options.dry_run and shutil.which("rustup"):
            selected = subprocess.run(["rustup", "which", "cargo"], capture_output=True, text=True)
            if selected.returncode == 0:
                cargo = selected.stdout.strip()
                toolchain = Path(cargo).resolve().parent.parent
                readonly.append(toolchain)
                environment["RUSTC"] = str(toolchain / "bin/rustc")
                environment["RUSTDOC"] = str(toolchain / "bin/rustdoc")
        commands = [[cargo, "build", "--locked", "--target-dir", work]]
        if settings.get("build_type", "Release") == "Release":
            commands[0].append("--release")
        if options.offline or mode:
            commands[0].append("--offline")
    elif kind == "python":
        # A independently consumable package tree, including non-Python assets.
        # CPython compiles every module; compilation failures fail the build.
        artifact = work / name
        if options.dry_run:
            print(f"[dry-run] copy Python package {source} -> {artifact}")
        else:
            if artifact.exists():
                shutil.rmtree(artifact)
            shutil.copytree(source, artifact, ignore=shutil.ignore_patterns("__pycache__", "DOMBuildFile", "DOMBuildPkg"), symlinks=True)
        commands = [[PYTHON3, "-m", "compileall", "-q", "-f", artifact]]
        cwd = work
    elif kind == "command":
        substitutions = {"sourceDir": str(source), "binaryDir": str(work), "jobs": str(options.jobs)}
        for command in recipe.get("commands", []):
            commands.append([re.sub(r"\$\{(sourceDir|binaryDir|jobs)\}", lambda m: substitutions[m[1]], word) for word in command])
        if not commands:
            raise BuildError(f"{name}: command recipe is empty")
    else:
        raise BuildError(f"{name}: unsupported recipe kind {kind}")
    # Acquisition is complete before entering a networkless sandbox.
    for command in commands:
        if not command:
            raise BuildError(f"{name}: command argv is empty")
        if options.dry_run:
            print(f"[dry-run] cwd={cwd} hermetic={mode}: {shlex.join(map(str, command))}")
            print(f"[dry-run] environment: {shlex.join(f'{k}={v}' for k, v in sorted(environment.items()))}")
        elif mode:
            sandbox(command, cwd, [work, home], readonly, environment)
        else:
            run(command, cwd=cwd, env=environment)
    if options.dry_run:
        return
    atomic_json(output / "result.json", {"version": 1, "package": name, "preset": options.preset, "hermetic": mode, "vendor": options.vendor, "dependencies": {n: acquisition.lock["packages"].get(n, {"vendored": True}) for n in dependencies}, "overlays": overlays, "recipe": recipe, "commands": [[str(a) for a in command] for command in commands]})


def workflow(argv):
    parser = argparse.ArgumentParser(description="Run a root-manifest installation workflow")
    parser.add_argument("--file", type=Path, default=Path("DOMBuildFile"))
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("name")
    parser.add_argument("arguments", nargs=argparse.REMAINDER)
    options = parser.parse_args(argv)
    if options.jobs < 1:
        parser.error("--jobs must be positive")
    manifest = options.file.resolve()
    entries = read_json(manifest).get("workflows", {})
    if options.name not in entries:
        raise BuildError(f"unknown workflow: {options.name}; available: {', '.join(entries)}")
    command = entries[options.name].get("command")
    if not isinstance(command, list) or not command or not all(isinstance(x, str) for x in command):
        raise BuildError("workflow command must be a nonempty argv array")
    binary = (options.build_dir or manifest.parent / "build/workflows" / options.name).resolve()
    values = {"sourceDir": str(manifest.parent), "binaryDir": str(binary), "jobs": str(options.jobs)}
    command = [re.sub(r"\$\{(sourceDir|binaryDir|jobs)\}", lambda m: values[m[1]], word) for word in command]
    arguments = options.arguments
    if arguments[:1] == ["--"]:
        arguments = arguments[1:]
    command += arguments
    if options.dry_run:
        print("[dry-run] " + shlex.join(command))
    else:
        run(command, cwd=manifest.parent)
    return 0


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if argv[:1] == ["workflow"]:
        return workflow(argv[1:])
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["build", "enact", "plan", "packages", "acquire", "presets", "graph"])
    parser.add_argument("targets", nargs="*")
    parser.add_argument("--file", type=Path, default=Path("DOMBuildFile"))
    parser.add_argument("--preset", default="default")
    parser.add_argument("--list-presets", action="store_true")
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument("--store", type=Path)
    parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--git-backend", choices=["libgit2", "git"],
                        help="Git acquisition transport (default: native build's libgit2)")
    parser.add_argument("--dry-run", action="store_true", help="validate and print actions without acquisition or execution")
    parser.add_argument("--vendor", action="store_true", help="explicitly use existing third_party sources")
    parser.add_argument("--venvfs", help="read-only mounted VenvFS/virtual-environment view")
    parser.add_argument("--backend", choices=list(BACKENDS),
                        help="force a build backend; native (DOMBuild's own DAG "
                             "engine) is the default")
    parser.add_argument("--hermetic", action="store_true",
                        help="run every action inside the sandbox (the default)")
    parser.add_argument("--no-hermetic", action="store_true",
                        help="run actions outside the sandbox")
    parser.add_argument("-v", "--verbose", action="store_true", help="log cached and executed nodes")
    parser.add_argument("--format", choices=list(dombuild_graph.FORMATS), default="json",
                        help="output format for the graph command")
    parser.add_argument("--output", type=Path, help="write graph output to a file instead of stdout")
    options = parser.parse_args(argv)
    if options.dry_run and options.command not in {"build", "enact", "acquire"}:
        parser.error("--dry-run is supported for build/enact/acquire only")
    if options.jobs < 1:
        parser.error("--jobs must be positive")
    composition = Composition(options.file)
    preset_path = composition.path.parent / composition.manifest.get("presets_file", "DOMBuildPresets.json")
    if options.command == "presets" or options.list_presets:
        values = read_json(preset_path).get("presets", {})
        for name, value in values.items():
            if not value.get("hidden", False):
                print(f"{name}\t{value.get('description', '')}")
        return 0
    settings = preset(preset_path, options.preset)
    # Manifest settings inherited from the root DOMBuildFile sit beneath the
    # selected preset, so a preset or CLI flag always wins over a local default.
    for key, value in composition.settings.items():
        settings.setdefault(key, value)
    if settings.get("require_venvfs") and not (options.venvfs or settings.get("venvfs")):
        raise BuildError("this preset requires --venvfs <mounted-view>")
    names = names_for(composition, options.targets, settings)
    options.build_dir = (options.build_dir or composition.path.parent / "build/dombuild").resolve()
    options.store = (options.store or options.build_dir / "pool").resolve()
    if options.command == "plan":
        print(json.dumps({"version": 1, "preset": options.preset, "settings": settings, "build": {n: composition.recipes[n] for n in names}}, indent=2))
        return 0
    if options.command == "packages":
        print(json.dumps({"version": 1, "packages": composition.packages}, indent=2))
        return 0
    if options.command == "graph":
        # Export the DAG without acquiring anything or executing any action.
        payload = build_graph(composition, options, settings, options.targets)
        text = dombuild_graph.render(payload, options.format, name=payload["name"])
        if options.output:
            options.output.parent.mkdir(parents=True, exist_ok=True)
            options.output.write_text(text, encoding="utf-8")
            print(f"{options.output} ({options.format})", file=sys.stderr)
        else:
            print(text, end="")
        return 0
    if options.dry_run:
        acquisition = Acquisition(composition, options.store, options.offline, options.vendor, dry_run=True, git_backend=options.git_backend)
        for name in names:
            recipe = composition.recipes[name]
            if options.command == "acquire":
                for dependency in recipe.get("requires", []):
                    acquisition.acquire(dependency, Path(recipe["source_root"]))
            else:
                build_package(name, recipe, acquisition, options, settings)
        return 0
    options.store.mkdir(parents=True, exist_ok=True)
    # Serializes pool publication and lock updates across concurrent invocations.
    # Platforms without POSIX locking (native Windows) run unlocked.
    with (options.store / ".lock").open("a") as lock:
        if fcntl is not None:
            fcntl.flock(lock, fcntl.LOCK_EX)
        acquisition = Acquisition(composition, options.store, options.offline, options.vendor, git_backend=options.git_backend)
        for name in names:
            if options.command == "acquire":
                recipe = composition.recipes[name]
                for dependency in recipe.get("requires", []):
                    acquisition.acquire(dependency, Path(recipe["source_root"]))
            else:
                build_package(name, composition.recipes[name], acquisition, options, settings)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (BuildError, OSError, ValueError, KeyError, subprocess.CalledProcessError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        sys.exit(1)
