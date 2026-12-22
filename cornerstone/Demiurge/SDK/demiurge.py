"""Embedding API for the Demiurge compiler and its CCAMR host."""
import ctypes
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
LIB = str(ROOT / "build/libdemiurge.so")


def native(action, source):
    if action not in ("compile", "script"):
        raise ValueError("expected compile or script")
    if "\0" in source:
        raise ValueError("unexpected NUL in source")
    lib = ctypes.CDLL(os.environ.get("LDEMIURGE", LIB))
    lib.demiurge_error.restype = ctypes.c_char_p
    lib.demiurge_free.argtypes = [ctypes.c_void_p]
    lib.demiurge_free.restype = None
    fn = getattr(lib, "demiurge_" + action)
    fn.argtypes = [ctypes.c_char_p]
    fn.restype = ctypes.c_void_p
    ptr = fn(source.encode())
    if not ptr:
        raise ValueError(lib.demiurge_error().decode())
    try:
        return ctypes.string_at(ptr).decode()
    finally:
        lib.demiurge_free(ptr)


def compile_source(source, *, target="mlvm", plugins=(), includes=(), budget=100000):
    """Compile an in-memory .dem or annotated CCAMR string, returning text."""
    cmd = [ROOT / "bin/demiurge", "--emit", target, "--budget", str(budget)]
    for flag, paths in [("--plugin", plugins), ("-I", includes)]:
        for path in paths:
            cmd.extend([flag, path])
    result = subprocess.run([*cmd, "-"], text=True, input=source, capture_output=True)
    if result.returncode:
        raise ValueError(result.stderr.strip())
    return result.stdout


def compile_file(path, **options):
    path = Path(path)
    options["includes"] = [path.parent, *options.get("includes", ())]
    return compile_source(path.read_text(encoding="utf8"), **options)


class Registry:
    """Python plugin entry point. Register once per compilation phase."""
    def __init__(self):
        self.libraries = {}
        self.synthesis = {}
        self.backends = {}

    def add(self, category, name, value):
        import re
        if not re.fullmatch(r"[a-zA-Z_]\w*", name, re.ASCII):
            raise ValueError(f"invalid extension name {name}")
        registry = getattr(self, category)
        if name in registry:
            raise ValueError(f"duplicate {category} registration: {name}")
        registry[name] = value

    def library(self, name, declarations):
        if not isinstance(declarations, str):
            raise TypeError("expected .dlib text")
        self.add("libraries", name, declarations)

    def method(self, name, callback):
        if not callable(callback):
            raise TypeError("expected synthesis callback")
        self.add("synthesis", name, callback)

    def backend(self, name, callback):
        if not callable(callback):
            raise TypeError("expected backend callback")
        self.add("backends", name, callback)
