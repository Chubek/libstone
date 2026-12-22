"""Tcl DSL interpreter for DOMTeXrc files.

A DOMTeXrc file is a Tcl script evaluated with ``tkinter.Tcl`` (no
display needed). Structural words (``document``, ``structure``,
``support``, ``commands``, ``packages``, ``remote``, ``local``) open
blocks whose bodies are evaluated with a custom ``unknown`` handler,
so every other ``key value`` line inside a block becomes a model
entry. ``[::this::glob pattern ...]`` expands relative to the rc
file, and ``$VARIABLE`` references resolve from ``--define`` values.
"""

from __future__ import annotations

import tkinter
from pathlib import Path
from typing import Any

STRUCTURAL = ("document", "structure", "support", "commands",
              "packages", "remote", "local")


def _quote_list(items: list[str]) -> str:
    """Format items as a Tcl list string."""
    parts = []
    for item in items:
        if item == "" or any(ch in item for ch in " \t\n{}[]$\"\\;"):
            parts.append("{" + item.replace("\\", "\\\\")
                         .replace("{", "\\{").replace("}", "\\}") + "}")
        else:
            parts.append(item)
    return " ".join(parts)


class Project:
    """Parsed DOMTeXrc model (plain JSON-able dicts)."""

    def __init__(self) -> None:
        self.model: dict[str, Any] = {
            "document": {},
            "structure": {"support": {}},
            "packages": {"packages": []},
            "commands": {},
        }


class Interpreter:
    """Owns a ``tkinter.Tcl`` interpreter bound to one rc file."""

    # Commands that keep working inside block bodies (everything else
    # builtin is masked so declarative `key value` lines win).
    KEEP = {"unknown", "rename"}

    def __init__(self, rc_path: Path, defines: dict[str, str] | None = None):
        self.rc_path = rc_path.resolve()
        self.rc_dir = self.rc_path.parent
        self.tcl = tkinter.Tcl()
        self.project = Project()
        self._stack: list[tuple[str, Any]] = []
        self._pending: str | None = None
        self._mask_depth = 0
        for name in STRUCTURAL:
            self.tcl.createcommand(name, self._block(name))
        self.tcl.createcommand("unknown", self._unknown)
        self.tcl.createcommand("::this::glob", self._glob)
        top = [w for w in self.tcl.splitlist(self.tcl.eval("info commands"))
               if "::" not in w and w not in STRUCTURAL
               and w not in self.KEEP and w != "::this::glob"]
        self._builtins = top
        base_defines = {
            "DOMLaTeXStdlibPath": "domimpl/domtex/domlatex/stdlib",
            "THIS_DIR": str(self.rc_dir),
        }
        base_defines.update(defines or {})
        for key, value in base_defines.items():
            self.tcl.setvar(key, value)

    # -- block handling -------------------------------------------------
    # Both `name {body}` and brace-on-next-line `name` + `{body}`
    # spellings work; the latter parks *name* in _pending until the
    # braced word arrives at `unknown`.
    def _block(self, name: str):
        def handler(*args: str) -> str:
            if not args:
                self._pending = name
                return ""
            if len(args) != 1:
                raise tkinter.TclError(
                    f"command {name!r} takes a single block body")
            body = args[0]
            if self._is_section(name):
                return self._open_section(name, body)
            # Same word used as a plain key inside another block
            # (e.g. `packages [...]` under `support`).
            if not self._stack:
                raise tkinter.TclError(
                    f"command {name!r} outside any block")
            _, frame = self._stack[-1]
            if isinstance(frame, dict):
                frame[name] = body
            return ""
        return handler

    def _is_section(self, name: str) -> bool:
        """Whether *name* opens a structural section in this context."""
        top = self._stack[-1][0] if self._stack else None
        if name in ("remote", "local"):
            return top == "packages"
        if name == "support":
            return top == "structure"
        return top is None

    def _open_section(self, name: str, body: str) -> str:
        self._pending = None
        self._mask_builtins(True)
        try:
            if name in ("remote", "local"):
                frame: Any = {"kind": name}
                self._stack.append((name, frame))
                try:
                    self.tcl.eval(body)
                finally:
                    self._stack.pop()
                self.project.model["packages"]["packages"].append(frame)
                return ""
            target: Any = self.project.model
            for part in self._context_path(name):
                target = target[part]
            self._stack.append((name, target))
            try:
                self.tcl.eval(body)
            finally:
                self._stack.pop()
            return ""
        finally:
            self._mask_builtins(False)

    def _mask_builtins(self, hide: bool) -> None:
        """Hide (or restore) Tcl builtins inside declarative bodies.

        Without this, keys colliding with builtins (``format``,
        ``package``, ``info``, …) would silently call Tcl instead of
        becoming model entries. ``unknown``/``rename`` and our own
        commands always stay live. Nesting-safe: only the outermost
        section toggles the renames.
        """
        if hide:
            if self._mask_depth == 0:
                for builtin in self._builtins:
                    self.tcl.eval(f"rename {builtin} __dx_orig_{builtin}")
            self._mask_depth += 1
        else:
            self._mask_depth -= 1
            if self._mask_depth == 0:
                for builtin in self._builtins:
                    self.tcl.eval(
                        f"rename __dx_orig_{builtin} {builtin}")

    @staticmethod
    def _context_path(name: str) -> list[str]:
        if name == "support":
            return ["structure", "support"]
        return [name]

    def _unknown(self, *args: str) -> str:
        if not args:
            raise tkinter.TclError("empty command")
        # A braced word following a bare section opener (`document`
        # newline `{ … }`) is that section's body. This wins over
        # key storage whenever the pending opener is structural here.
        if (self._pending is not None and len(args) == 1 and
                self._is_section(self._pending)):
            name, self._pending = self._pending, None
            return self._open_section(name, args[0])
        self._pending = None
        if not self._stack:
            raise tkinter.TclError(
                f"unknown command {args[0]!r} outside any block")
        _, frame = self._stack[-1]
        key = args[0]
        rest = list(args[1:])
        if isinstance(frame, dict):
            frame[key] = rest[0] if len(rest) == 1 else rest
        return ""

    # -- helpers --------------------------------------------------------
    def _glob(self, *patterns: str) -> str:
        found: list[str] = []
        for pattern in patterns:
            for match in sorted(self.rc_dir.glob(pattern)):
                if match.is_file():
                    found.append(match.relative_to(self.rc_dir).as_posix())
        return _quote_list(found)

    def split(self, value: Any) -> list[str]:
        if isinstance(value, list):
            return [str(v) for v in value]
        if not isinstance(value, str) or value == "":
            return []
        try:
            return list(self.tcl.splitlist(value))
        except tkinter.TclError:
            return [value]

    def eval_file(self) -> dict[str, Any]:
        self.tcl.eval(self.rc_path.read_text(encoding="utf-8"))
        return self.project.model


def load_rc(path: str | Path,
            defines: dict[str, str] | None = None) -> tuple[dict, Interpreter]:
    """Parse *path* and return ``(model, interpreter)``."""
    interp = Interpreter(Path(path), defines)
    return interp.eval_file(), interp
