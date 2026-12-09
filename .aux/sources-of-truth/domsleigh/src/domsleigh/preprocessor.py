"""Deterministic preprocessor for common Ghidra SLEIGH directives."""
from __future__ import annotations
from pathlib import Path
import re
from typing import Mapping

class PreprocessorError(ValueError):
    pass

_DIRECTIVE = re.compile(r"^\s*@(?P<name>[A-Za-z_]\w*)(?:\s+(?P<arg>.*?))?\s*$")
_INCLUDE = re.compile(r"^[\"<]([^\">]+)[\">]\s*;?(?:\s*(?://|#).*)?$")
_IDENT = re.compile(r"\$\(([A-Za-z_]\w*)\)|\b([A-Za-z_]\w*)\b")

def _expand(value: str, macros: Mapping[str, str]) -> str:
    def repl(m: re.Match[str]) -> str:
        key = m.group(1) or m.group(2)
        return str(macros[key]) if key in macros else m.group(0)
    for _ in range(32):
        new = _IDENT.sub(repl, value)
        if new == value: break
        value = new
    return value

def _condition(expr: str, macros: Mapping[str, str]) -> bool:
    expr = expr.strip()
    def atom(part: str) -> bool:
        part = part.strip().strip("()")
        md = re.fullmatch(r"defined\s*\(\s*([A-Za-z_]\w*)\s*\)", part)
        if md: return md.group(1) in macros
        if "==" in part:
            left, right = (x.strip().strip('"') for x in part.split("==", 1))
            return _expand(left, macros).strip('"') == _expand(right, macros).strip('"')
        val = _expand(part, macros).strip().strip('"')
        return val not in {"", "0", "false", "False"}
    return any(all(atom(x) for x in group.split("&&")) for group in expr.split("||"))

def preprocess(source: str, *, filename: str | Path | None = None,
               include_paths: list[str | Path] | None = None,
               defines: Mapping[str, str | int | bool] | None = None,
               strict: bool = False, _seen: set[Path] | None = None,
               _nested: bool = False) -> str:
    macros = {k: str(v) for k, v in (defines or {}).items()}
    seen = _seen if _seen is not None else set()
    base = Path(filename).resolve().parent if filename else None
    paths = [Path(p).resolve() for p in (include_paths or [])]
    active, stack, out = True, [], []
    for lineno, raw in enumerate(source.splitlines(), 1):
        m = _DIRECTIVE.match(raw)
        if not m:
            if active: out.append(_expand(raw, macros))
            continue
        name, arg = m.group("name").lower(), (m.group("arg") or "").strip()
        if name in {"ifdef", "ifndef", "if"}:
            parent = active
            cond = (arg in macros) if name == "ifdef" else ((arg not in macros) if name == "ifndef" else _condition(arg, macros))
            stack.append(active); active = parent and cond
        elif name == "else":
            if not stack: raise PreprocessorError(f"unexpected @else at line {lineno}")
            active = stack[-1] and not active
        elif name == "endif":
            if not stack: raise PreprocessorError(f"unexpected @endif at line {lineno}")
            active = stack.pop()
        elif not active:
            continue
        elif name == "define":
            parts = arg.split(None, 1)
            if parts: macros[parts[0]] = _expand(parts[1], macros) if len(parts) > 1 else "1"
        elif name == "undef":
            macros.pop(arg.split()[0] if arg else "", None)
        elif name == "include":
            im = _INCLUDE.match(arg)
            if not im:
                if strict: raise PreprocessorError(f"malformed @include at line {lineno}")
                continue
            target = im.group(1)
            found = next((p for p in (([base / target] if base else []) + [x / target for x in paths]) if p.is_file()), None)
            if found is None:
                if strict: raise FileNotFoundError(target)
                out.append(f"// missing include: {target}"); continue
            found = found.resolve()
            if found in seen:
                if strict: raise PreprocessorError(f"include cycle involving {found}")
                continue
            out.append(preprocess(found.read_text(encoding="utf-8"), filename=found, include_paths=paths, defines=macros, strict=strict, _seen=seen | {found}, _nested=True))
        else:
            out.append(raw)
    # A conditional may intentionally begin in one included file and end in
    # its parent (ARMv8.sinc in the reference library does this).
    if stack and strict and not _nested: raise PreprocessorError("unterminated conditional directive")
    return "\n".join(out) + ("\n" if source.endswith("\n") else "")

def preprocess_file(path: str | Path, **kwargs: object) -> str:
    p = Path(path)
    return preprocess(p.read_text(encoding="utf-8"), filename=p, **kwargs)

__all__ = ["PreprocessorError", "preprocess", "preprocess_file"]
