from __future__ import annotations
from typing import Any
from .serialize_json import to_data

def _sx(v: Any) -> str:
    if isinstance(v, dict):
        return "(" + " ".join(f"({ _sx(str(k))} {_sx(x)})" for k, x in v.items()) + ")"
    if isinstance(v, (list, tuple)):
        return "(" + " ".join(_sx(x) for x in v) + ")"
    if isinstance(v, str): return '"' + v.replace("\\", "\\\\").replace('"', '\\"') + '"'
    if v is True: return "#t"
    if v is False: return "#f"
    if v is None: return "()"
    return str(v)

def dumps(value: Any, **_: Any) -> str:
    return _sx(to_data(value))

__all__ = ["dumps"]
