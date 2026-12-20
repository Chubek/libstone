"""Small subprocess-based Python client for the Typus command line interface."""

import json
import os
from pathlib import Path
import subprocess
import sys


class TypusError(Exception):
    """A Typus invocation failed, timed out, or could not be started."""

    def __init__(self, message, *, command=(), returncode=None, stdout="", stderr=""):
        super().__init__(message)
        self.command = tuple(command)
        self.returncode = returncode
        self.stdout = stdout
        self.stderr = stderr


class Typus:
    """Run each query in a fresh Typus process against a book on disk.

    command is an argument sequence, not a shell command. By default it runs
    the sibling ``typus`` Python script with the current Python interpreter.
    """

    def __init__(self, command=None, *, timeout=30, cwd=None):
        if command is None:
            here = Path(__file__).resolve().parent
            script = here / "typus"
            if not script.is_file():
                script = here.parent / "typus"
            command = (sys.executable, str(script))
        if isinstance(command, (str, bytes, os.PathLike)):
            raise TypeError("command must be an argument sequence, not a string")
        self.command = tuple(os.fspath(arg) for arg in command)
        if not self.command:
            raise ValueError("command must not be empty")
        if timeout is not None and timeout <= 0:
            raise ValueError("timeout must be positive or None")
        self.timeout = timeout
        self.cwd = cwd

    def run(self, *args):
        """Run CLI arguments and return stdout unchanged; raise on failure."""
        command = (*self.command, *(os.fspath(arg) for arg in args))
        try:
            result = subprocess.run(command, cwd=self.cwd, capture_output=True,
                                    text=True, encoding="utf-8", errors="replace",
                                    timeout=self.timeout, check=False)
        except subprocess.TimeoutExpired as exc:
            raise TypusError("Typus timed out", command=command) from exc
        except OSError as exc:
            raise TypusError(f"Could not start Typus: {exc}", command=command) from exc
        if result.returncode:
            raise TypusError(
                f"Typus exited with status {result.returncode}: {result.stderr.strip()}",
                command=command, returncode=result.returncode,
                stdout=result.stdout, stderr=result.stderr,
            )
        return result.stdout

    def check(self, book):
        return self.run("check", book).strip()

    def normalize(self, book, expression, *, theory=None):
        args = ["normalize", book, expression]
        if theory is not None:
            args.extend(("--theory", theory))
        return self.run(*args).strip()

    def infer(self, book, expression, *, context=None, theory=None, core=False, depth=None):
        args = ["infer", book, expression]
        if context is not None:
            args.extend(("--context", context))
        if theory is not None:
            args.extend(("--theory", theory))
        if core:
            args.append("--core")
        if depth is not None:
            args.extend(("--depth", str(depth)))
        return self.run(*args).strip()

    def verify(self, book, expression, expected_type, *, theory=None):
        args = ["verify", book, expression, expected_type]
        if theory is not None:
            args.extend(("--theory", theory))
        return self.run(*args).strip()

    def subtype(self, book, source, target):
        return self.run("subtype", book, source, target).strip()

    def _json(self, *args):
        output = self.run(*args)
        try:
            return json.loads(output)
        except ValueError as exc:
            raise TypusError("Typus returned invalid JSON", command=(*self.command, *args),
                             stdout=output) from exc

    def derive(self, book, judgment, *, context=None, depth=None):
        args = ["derive", book, judgment]
        if context is not None:
            args.extend(("--context", context))
        if depth is not None:
            args.extend(("--depth", str(depth)))
        return self._json(*args)

    def emit(self, book):
        return self._json("emit", book)

    def typemap(self, book, *, target=None, xbind_typedefs=None):
        """Return the versioned synthesis type map for a checked book."""
        args = ["typemap", book]
        if target is not None:
            args.extend(("--target", target))
        if xbind_typedefs is not None:
            args.extend(("--xbind-typedefs", xbind_typedefs))
        return self._json(*args)

    def replay_ir(self, book, artifact_file):
        """Recheck a TypedIR JSON file against the supplied book."""
        self.run("replay-ir", book, artifact_file)
        return True

    def typed_ir(self, book, expression, *, expected=None, headstone=None, solver=None):
        """Return a checked single-expression TypedIR; solver results are trusted."""
        if headstone is not None and solver is not None:
            raise ValueError("choose only one SMT backend")
        args = ["typed-ir", book, expression]
        if expected is not None:
            args.extend(("--expected", expected))
        if headstone is not None:
            args.extend(("--headstone", headstone))
        if solver is not None:
            if isinstance(solver, (str, bytes, os.PathLike)) or not solver:
                raise ValueError("solver must be a nonempty argument sequence")
            args.extend(("--solver", solver[0]))
            args.extend("--solver-arg=" + os.fspath(arg) for arg in solver[1:])
        return self._json(*args)


# Keep the historical subprocess client importable on its own. Load the new
# persistent SDK only when a caller requests it, including with PYTHONPATH=sdk.
__all__ = ["Typus", "TypusError", "Session", "Spec", "Term", "Language",
           "Judgment", "EmbeddingError", "API_VERSION"]


def __getattr__(name):
    exports = {"Session", "Spec", "Term", "Language", "Judgment",
               "EmbeddingError", "API_VERSION"}
    if name not in exports:
        raise AttributeError(name)
    import importlib
    here = Path(__file__).resolve().parent
    if not (here / "typus_embed.py").is_file():
        here = here.parent
    entry = str(here)
    # The sibling modules are imported eagerly by typus_embed; no persistent
    # sys.path entry or CLI subprocess is needed for subsequent kernel calls.
    sys.path.insert(0, entry)
    try:
        module = importlib.import_module("typus_embed")
        if Path(module.__file__).resolve() != (here / "typus_embed.py").resolve():
            raise ImportError("a different Typus embedding SDK is already imported")
    finally:
        sys.path.remove(entry)
    value = getattr(module, "TypusError" if name == "EmbeddingError" else name)
    globals()[name] = value
    return value
