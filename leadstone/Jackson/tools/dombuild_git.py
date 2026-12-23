"""Git acquisition through DOMBuild's native transport."""
import os
from pathlib import Path
import shutil
import subprocess


def command():
    for value in (os.environ.get("DOMBUILD_EXECUTABLE_PATH"),
                  os.environ.get("DOMBUILD_BIN"), shutil.which("dombuild")):
        if value:
            return [value, "git"]
    root = Path(__file__).resolve().parents[2]
    for binary in (root / "build/dombuild/dombuild", root / "build-dombuild/dombuild"):
        if binary.is_file():
            return [str(binary), "git"]
    raise ValueError("Git acquisition requires a built DOMBuild; set DOMBUILD_BIN "
                     "or opt out with --git-backend git")


def fetch(url, revision, destination, backend=None, depth=1):
    argv = command() + ["fetch", "--url", url, "--revision", revision,
                        "--destination", str(destination), "--depth", str(depth)]
    if backend:
        argv += ["--backend", backend]
    result = subprocess.run(argv, check=True, stdout=subprocess.PIPE, text=True)
    return result.stdout.strip()


def reachable(url, backend=None):
    argv = command() + ["ls-remote", url]
    if backend:
        argv += ["--backend", backend]
    subprocess.run(argv, check=True, capture_output=True, text=True, timeout=30)
