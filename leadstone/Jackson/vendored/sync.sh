#!/bin/sh
# Re-export DOMBuild's vendored dependencies from their pinned upstream commits.
# Usage: sh dombuild/vendored/sync.sh [--latest]
#   --latest  follow each upstream HEAD instead of VENDORED.lock.json, then
#             record the resolved commits back into the lock file.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
lock="$here/VENDORED.lock.json"
mode="${1:-pinned}"
if ! command -v python3 >/dev/null 2>&1; then
    printf '%s\n' 'sync.sh: python3 is required (git is needed before DOMBuild is bootstrapped)' >&2
    exit 1
fi
python3 - "$lock" "$here" "$mode" <<'PY'
import importlib.util, json, os, shutil, subprocess, sys, tempfile
from pathlib import Path

lock_path, here, mode = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
lock = json.loads(lock_path.read_text())
spec = importlib.util.spec_from_file_location("dombuild_git", here.parent / "tools/dombuild_git.py")
transport = importlib.util.module_from_spec(spec)
spec.loader.exec_module(transport)
try:
    transport.command()
    native = os.environ.get("DOMBUILD_GIT_BACKEND") != "git"
except ValueError:
    native = False  # bootstrap: no DOMBuild binary exists yet
for name in sorted(lock["packages"]):
    spec = lock["packages"][name]
    revision = "HEAD" if mode == "--latest" else spec["commit"]
    print(f"vendoring {name} @ {revision}", flush=True)
    with tempfile.TemporaryDirectory() as work:
        checkout = Path(work) / "checkout"
        if native:
            commit = transport.fetch(spec["github"], revision, checkout)
        else:
            subprocess.run(["git", "clone", "-q", "--depth", "1",
                            spec["github"], str(checkout)], check=True)
            if revision != "HEAD":
                subprocess.run(["git", "-C", str(checkout), "fetch", "-q",
                                "--depth", "1", "origin", revision], check=True)
                subprocess.run(["git", "-C", str(checkout), "checkout", "-q",
                                "--detach", "FETCH_HEAD", "--"], check=True)
            commit = subprocess.check_output(
                ["git", "-C", str(checkout), "rev-parse", "HEAD"], text=True).strip()
        print(f"  resolved {name} to {commit}", flush=True)
        shutil.rmtree(checkout / ".git")
        if spec.get("keep"):
            import fnmatch
            for child in list(checkout.iterdir()):
                if not any(fnmatch.fnmatch(child.name, pattern)
                           for pattern in spec["keep"]):
                    shutil.rmtree(child) if child.is_dir() else child.unlink()
        destination = here / name
        if destination.exists():
            shutil.rmtree(destination)
        shutil.move(str(checkout), str(destination))
        spec["commit"] = commit
if mode == "--latest":
    lock_path.write_text(json.dumps(lock, indent=2, sort_keys=True) + "\n")
    print("VENDORED.lock.json updated.")
PY
