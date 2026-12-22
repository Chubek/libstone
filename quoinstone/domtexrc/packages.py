"""Package manager for DOMTeXrc ``packages`` sections.

A package entry comes from a ``remote {…}`` or ``local {…}`` block::

    remote { name "domgraph"
             origin "https://example.test/domgraph-1.4.0.tar.gz"
             ref "1.4.0" }
    local  { name "localtheme"
             path "support/localtheme" }

Remote origins are HTTP(S) tarballs/zips (``file://`` works too,
handy for tests) or Git checkouts (``git+https://…`` or a ``.git``
URL). Whatever the source, handling is driven by the package's own
DOMTeXrc when present: its ``support`` globs select the installable
``.sty``/``.cls`` files. Without one, the whole tree ships.
"""

from __future__ import annotations

import json
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request
import zipfile
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any
from . import dsl as dsl_mod

MANIFEST = ".domtex-package.json"
RC_NAME = "DOMTeXrc"


@dataclass
class Package:
    name: str
    kind: str  # "remote" or "local"
    origin: str = ""
    path: str = ""
    ref: str = ""
    files: list[str] = field(default_factory=list)

    @classmethod
    def from_model(cls, entry: dict[str, Any]) -> "Package":
        files = entry.get("files", [])
        if isinstance(files, str):
            files = [files] if files else []
        return cls(name=str(entry.get("name", "")),
                   kind=str(entry.get("kind", "")),
                   origin=str(entry.get("origin", "")),
                   path=str(entry.get("path", "")),
                   ref=str(entry.get("ref", "")),
                   files=[str(f) for f in files])


def packages_from_model(model: dict[str, Any]) -> tuple[str, list[Package]]:
    section = model.get("packages", {}) or {}
    raw = section.get("packages", []) or []
    return str(section.get("dir", "texmf")), \
        [Package.from_model(e) for e in raw if isinstance(e, dict)]


def validate(entries: list[Package]) -> list[str]:
    errors = []
    seen: set[str] = set()
    for pkg in entries:
        if not pkg.name:
            errors.append("package entry without a name")
            continue
        if pkg.name in seen:
            errors.append(f"duplicate package {pkg.name!r}")
        seen.add(pkg.name)
        if pkg.kind == "remote" and not pkg.origin:
            errors.append(f"remote package {pkg.name!r} without origin")
        elif pkg.kind == "local" and not pkg.path:
            errors.append(f"local package {pkg.name!r} without path")
        elif pkg.kind not in ("remote", "local"):
            errors.append(f"package {pkg.name!r} has unknown kind "
                          f"{pkg.kind!r}")
    return errors


def is_git_origin(origin: str) -> bool:
    low = origin.lower()
    return low.startswith("git+") or low.endswith(".git")


def _git_url(origin: str) -> str:
    return origin[4:] if origin.lower().startswith("git+") else origin


def fetch_git(origin: str, ref: str, dest: Path) -> None:
    url = _git_url(origin)
    cmd = ["git", "clone", "--depth", "1"]
    if ref:
        cmd += ["--branch", ref]
    cmd += [url, str(dest)]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"git clone failed for {url}: "
                           f"{proc.stderr.strip()}")


def fetch_http(origin: str, dest: Path) -> Path:
    dest.mkdir(parents=True, exist_ok=True)
    tmp = dest / "download"
    urllib.request.urlretrieve(origin, tmp)
    return tmp


def extract_archive(archive: Path, dest: Path) -> None:
    dest.mkdir(parents=True, exist_ok=True)
    name = archive.name
    if zipfile.is_zipfile(archive):
        with zipfile.ZipFile(archive) as zf:
            zf.extractall(dest)
    elif tarfile.is_tarfile(archive):
        with tarfile.open(archive) as tf:
            tf.extractall(dest, filter="data")
    else:
        raise RuntimeError(f"unsupported archive format: {name}")
    # Collapse a single top-level directory (GitHub-style tarballs).
    kids = [p for p in dest.iterdir()]
    if len(kids) == 1 and kids[0].is_dir():
        inner = kids[0]
        tmp = dest.with_name(dest.name + ".x")
        inner.rename(tmp)
        dest.rmdir()
        tmp.rename(dest)


def materialize(pkg: Package, rc_dir: Path, cache: Path) -> Path:
    """Fetch (if remote) and return the package source directory."""
    if pkg.kind == "local":
        src = (rc_dir / pkg.path).resolve()
        if not src.is_dir():
            raise RuntimeError(f"local package {pkg.name!r} not found: "
                               f"{src}")
        return src
    cache.mkdir(parents=True, exist_ok=True)
    dest = cache / pkg.name
    if is_git_origin(pkg.origin):
        if not dest.is_dir():
            fetch_git(pkg.origin, pkg.ref, dest)
        return dest
    if dest.is_dir():
        shutil.rmtree(dest)
    dest.mkdir(parents=True)
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = Path(tmp)
        archive = fetch_http(pkg.origin, tmp_path)
        extract_archive(archive, dest)
    return dest


def select_files(pkg: Package, src: Path) -> list[str]:
    """Decide which files ship, honouring the package DOMTeXrc first."""
    rc = src / RC_NAME
    if rc.is_file():
        from .dsl import load_rc  # local import: single source of parsing
        model, sub = load_rc(rc)
        support = ((model.get("structure", {}) or {}).get("support", {})
                   or {})
        patterns: list[str] = []
        for key in ("packages", "classes"):
            patterns.extend(sub.split(support.get(key, [])))
        picked = []
        for pattern in patterns:
            picked.extend(sorted(str(p.relative_to(src).as_posix())
                                 for p in sorted(src.glob(pattern))
                                 if p.is_file()))
        if picked:
            return picked
    if pkg.files:
        picked = []
        for pattern in pkg.files:
            picked.extend(sorted(str(p.relative_to(src).as_posix())
                                 for p in sorted(src.glob(pattern))
                                 if p.is_file()))
        return picked
    return sorted(str(p.relative_to(src).as_posix())
                  for p in sorted(src.rglob("*"))
                  if p.is_file() and ".git" not in p.parts)


def install_package(pkg: Package, rc_dir: Path, install_dir: Path,
                    cache: Path) -> dict[str, Any]:
    """Install one package; return its manifest dict."""
    src = materialize(pkg, rc_dir, cache)
    files = select_files(pkg, src)
    if not files:
        raise RuntimeError(f"package {pkg.name!r} ships no files")
    dest = install_dir / "packages" / pkg.name
    if dest.exists():
        shutil.rmtree(dest)
    for rel in files:
        target = dest / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src / rel, target)
    manifest = {"name": pkg.name, "kind": pkg.kind,
                "origin": pkg.origin or pkg.path, "ref": pkg.ref,
                "files": files}
    (dest / MANIFEST).write_text(json.dumps(manifest, indent=2),
                                 encoding="utf-8")
    return manifest


def list_installed(install_dir: Path) -> list[dict[str, Any]]:
    out = []
    root = install_dir / "packages"
    if not root.is_dir():
        return out
    for child in sorted(root.iterdir()):
        manifest = child / MANIFEST
        if manifest.is_file():
            out.append(json.loads(manifest.read_text(encoding="utf-8")))
    return out
