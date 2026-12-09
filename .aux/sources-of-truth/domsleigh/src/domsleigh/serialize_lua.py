from __future__ import annotations
from typing import Any
from .serialize_json import to_data

def _lua(v: Any) -> str:
    if v is None: return "nil"
    if v is True: return "true"
    if v is False: return "false"
    if isinstance(v, (int, float)): return repr(v)
    if isinstance(v, str): return '"' + v.replace("\\", "\\\\").replace('"', '\\"') + '"'
    if isinstance(v, dict):
        return "{ " + ", ".join(f"[{_lua(str(k))}] = {_lua(x)}" for k, x in v.items()) + " }"
    if isinstance(v, (list, tuple)):
        return "{ " + ", ".join(_lua(x) for x in v) + " }"
    return _lua(str(v))

def dumps(value: Any, **_: Any) -> str:
    return _lua(to_data(value))

__all__ = ["dumps"]
